#!/bin/bash
# prove.sh [STEP...]: prove Vortex's fused dot product, the unit its tensor core multiplies matrices with, against its
# written contract and its latency (docs/research/rtl.md).  Without arguments it runs every step.
#
# The source is fetched at the pinned commit into $VORTEX (default external/vortex); netlists and logs go to $BUILD.
# Needs yosys with read_slang built in, yosys-abc, bitwuzla and python3 on PATH (the OSS CAD Suite of 2026-12-25).
# Prints one line per statement and exits 1 unless every statement ends as expected.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
V=${VORTEX:-$HERE/../../../../external/vortex}
B=${BUILD:-$V/formal}
PIN=4c548cf05f83cf6cb5943821e97c351e8bf9c74f
LIMIT=${LIMIT:-600}
if [ ! -d "$V/hw/rtl" ]; then
  mkdir -p "$V" && curl -fsSL --retry 3 -o "$V/source.tgz" "https://codeload.github.com/vortexgpgpu/vortex/tar.gz/$PIN" &&
    tar -xzf "$V/source.tgz" -C "$V" --strip-components=1 || exit 1
fi
mkdir -p "$B/gen"
F="-DVX_CFG_XLEN=32 -DVX_CFG_EXT_TCU_ENABLE"
[ -f "$B/gen/VX_config.vh" ] || python3 "$V/ci/gen_config.py" -c "$V/VX_config.toml" -f verilog --cflags="$F" -o "$B/gen/VX_config.vh" || exit 1
[ -f "$B/gen/VX_types.vh" ] || python3 "$V/ci/gen_config.py" -c "$V/VX_types.toml" -f verilog -r --cflags="$F" -o "$B/gen/VX_types.vh" || exit 1
ok=1

# netlist NAME TOP LATENCY "PARAMETERS" [FILE...]: NAME.aig from TOP; the FILEs stand for modules of the same name.
# With WORDS=1 NAME.smt2 instead, whose operations are on words.  With ALL=1 the unit is built for the 8-bit formats too,
# not for FP16 and BF16 alone as by default.
netlist() {
  local n=$1 top=$2 lat=$3 p=$4 r=${RTL:-$V/hw/rtl} g= out
  shift 4
  for x in $p; do g="$g -G $x"; done
  [ -z "${ALL:-}" ] || g="$g -D VX_CFG_TCU_FP8_ENABLE -D VX_CFG_TCU_INT8_ENABLE"
  out="memory; opt -nodffe -nosdff; async2sync; dffunmap; techmap; opt -nodffe -nosdff; aigmap; opt_clean; stat
    write_aiger -symbols $B/$n.aig"
  [ -z "${WORDS:-}" ] || out="opt_clean; stat; write_smt2 -stbv -wires $B/$n.smt2"
  yosys -p "read_slang --top $top $g -D SYNTHESIS -D ASIC -D VX_CFG_XLEN=32 -D VX_CFG_EXT_TCU_ENABLE \
    -D VX_CFG_TCU_LATENCY=$lat -I $B/gen -I $r -I $r/libs -I $r/tcu -I $r/tcu/tfr -I $V/hw/dpi \
    -y $r/tcu/tfr -y $r/libs -y $r/tcu -Y .sv $r/VX_gpu_pkg.sv $r/tcu/VX_tcu_pkg.sv $HERE/lemmas.sv $HERE/contract.sv $*
    hierarchy -check -top $top; proc; flatten; $out" > "$B/$n.log" 2>&1 && return
  echo "$n: NO NETLIST ($(grep -m1 -i error "$B/$n.log" | cut -c1-200))"
  ok=0
  return 1
}

# same NAME EXPECTED [FRAME]: the pairs of NAME.aig are equal, for a sequential netlist in the given frame (counted from
# 0) from any state of the registers without an initial value.
same() {
  local n=$1 want=$2 f=${3:-} t0=$SECONDS log read
  [ -f "$B/$n.aig" ] || return
  log=$B/$n.${f:-c}.abc
  read="read_aiger $B/$n.aig; strash; &get -n"
  [ -z "$f" ] || read="read_aiger $B/$n.aig; frames -i -F $((f + 1)); cone -O $((64 * f)) -R 64; strash; &get -n"
  timeout $((LIMIT + 60)) yosys-abc -c "$read; &ps; &cec -m -d -v -T $LIMIT -C 100000000" > "$log" 2>&1
  local got=undecided
  grep -q 'NOT EQUIVALENT' "$log" && got=different
  grep -q 'are equivalent' "$log" && got=equal
  echo "$n${f:+ after $f cycles}: $got$([ "$got" = "$want" ] || echo " (expected $want)") ($((SECONDS - t0)) s)"
  [ "$got" = "$want" ] || ok=0
}

# never NAME TOP COUNT: none of the COUNT outputs `bad` of NAME.smt2 is ever 1.
never() {
  local n=$1 top=$2 count=$3 t0=$SECONDS got
  { echo '(set-logic QF_BV)'
    cat "$B/$n.smt2"
    echo "(declare-const st |${top}_s|)"
    for i in $(seq 0 $((count - 1))); do
      echo "(push 1) (assert (= ((_ extract $i $i) (|${top}_n bad| st)) #b1)) (check-sat) (pop 1)"
    done; } > "$B/$n.query.smt2"
  timeout "$LIMIT" bitwuzla "$B/$n.query.smt2" > "$B/$n.out" 2>&1
  got="$(grep -c '^unsat' "$B/$n.out") of $count cases"
  echo "$n: equal in $got ($((SECONDS - t0)) s)"
  [ "$got" = "$count of $count cases" ] || ok=0
}

# value NAME EXPECTED LATENCY "PARAMETERS": the value statement, with multipliers, adder tree and comparison matrix
# replaced by plain arithmetic.
value() {
  netlist "$1" value "$3" "LAT=$3 $4" "$S/wallace_mul.sv" "$S/csa_tree.sv" "$S/max_exp.sv" && same "$1" "$2" "$3"
}

# timing NAME LATENCY "PARAMETERS": the output depends on the inputs LATENCY cycles before, and not one cycle off.
timing() {
  netlist "$1" timing "$2" "LAT=$2 $3" && same "$1" equal "$2" && same "$1" different $(($2 - 1)) && same "$1" different $(($2 + 1))
}

# parts NAME N WIDTHS M: the lemmas about the adders and comparisons of a unit of N words, its accumulator M bits wide
# and made of compressors of WIDTHS bits.
parts() {
  local n=$1 w
  netlist "largest$n" largest 4 "N=$2" && same "largest$n" equal
  netlist "count$n" count 4 "N=$2" && same "count$n" equal
  for w in $3; do
    netlist "csa42$n-$w" csa42 4 "W=$w M=$4" && same "csa42$n-$w" equal
  done
  netlist "tree$n" tree 4 "N=$2" "$S/csa_42.sv" && same "tree$n" equal
  netlist "acc$n" acc 4 "N=$2" "$S/csa_tree_pass.sv" && same "acc$n" equal
  WORDS=1 netlist "sum$n" sum 4 "N=$2" && never "sum$n" sum 2
}

# evaluate NAME N LATENCY FORMAT...: run the unit and the contract.
evaluate() {
  local n=$1 size=$2 lat=$3 args=
  shift 3
  netlist "unit$n" unit "$lat" "N=$size LAT=$lat" || return
  for f in "$@"; do
    netlist "spec$n-$f" spec 4 "N=$size FMT=$(code "$f")" || return
    args="$args $f=$B/spec$n-$f.aig"
  done
  python3 "$HERE/evaluate.py" "$size" "$lat" "$B/unit$n.aig" $args || ok=0
}
code() {
  case $1 in fp16) echo 2 ;; bf16) echo 3 ;; fp8) echo 4 ;; bf8) echo 5 ;; int8) echo 17 ;; uint8) echo 18 ;; esac
}

# broken NAME FILE TEXT REPLACEMENT: sets RTL to a copy of the source with one line changed.
broken() {
  RTL=$B/broken/$1
  mkdir -p "$RTL" && cp -R "$V/hw/rtl/." "$RTL/" || exit 1
  python3 - "$RTL/$2" "$3" "$4" <<'END' || { echo "$1: NOT CHANGED"; ok=0; return 1; }
import sys
path, old, new = sys.argv[1:]
text = open(path).read()
if text.count(old) != 1:
    sys.exit(1)
open(path, 'w').write(text.replace(old, new))
END
}

S=$HERE/spec
EIGHT="fp8 bf8 int8 uint8"
steps=${*:-parts evaluate timing value lanes broken evaluate8 timing8 value8 lanes8 broken8 parts_wide evaluate_wide timing_wide value_wide}
for s in $steps; do
  case $s in
  # the default unit: two words, FP16 and BF16
  parts)
    netlist mul11 mul 4 B=11 && netlist mul4 mul 4 B=4 && { python3 "$HERE/evaluate.py" mul "$B/mul11.aig" "$B/mul4.aig" || ok=0; }
    parts "" 2 "30 31" 30 ;;
  evaluate)
    evaluate "" 2 4 fp16 bf16 ;;
  timing)
    timing time4 4 ""
    timing time5 5 "" ;;
  value)
    for lat in 4 5; do
      for f in fp16 bf16; do value "$f-$lat" equal $lat "FMT=$(code $f)"; done
    done ;;
  lanes)
    netlist lanes_time timing 4 "LAT=4 LM=1" && same lanes_time equal 4
    for f in fp16 bf16; do value "lanes_$f" equal 4 "FMT=$(code $f) LM=1"; done ;;
  broken)
    # a sticky bit from a shift that loses nothing
    broken sticky tcu/tfr/VX_tcu_tfr_align.sv 'shift_lo[i] > SHIFT_W' 'shift_lo[i] >= SHIFT_W' && value sticky different 4 ""
    # ties always up
    broken ties tcu/tfr/VX_tcu_tfr_norm_round.sv 'guard_bit && (sticky_bit || lsb_bit)' 'guard_bit' && value ties different 4 ""
    # subnormal results on a grid one place off
    broken grid tcu/tfr/VX_tcu_fedp_tfr.sv "\$signed(EXP_W'(129))" "\$signed(EXP_W'(128))" && value grid different 4 ""
    # negations without their added ones
    broken ones tcu/tfr/VX_tcu_tfr_acc.sv "WO'(fp_neg_count)" "WO'(1'b0)" && value ones different 4 ""
    # infinity times zero not a NaN
    broken infzero tcu/tfr/VX_tcu_tfr_mul_f16.sv 'nan_in | inf_z;' 'nan_in;' && value infzero different 4 ""
    # the exponent of the next inputs, one register early
    broken early tcu/tfr/VX_tcu_fedp_tfr.sv '$signed(s2_max_exp) -' '$signed(s1_max_exp) -' &&
      netlist early timing 4 LAT=4 && same early different 4
    # a carry lost in the compressor, and an operand counted twice in the tree
    broken carry libs/VX_csa_42.sv '(x1 & x2) | (x2 & x3) | (x1 & x3)' '(x1 & x2) | (x2 & x3)' &&
      netlist carry csa42 4 "" && same carry different
    broken twice libs/VX_csa_tree.sv '.d(WI'"'"'(operands[OP_B_IDX]))' '.d(WI'"'"'(operands[OP_A_IDX]))' &&
      netlist twice tree 4 "" "$S/csa_42.sv" && same twice different
    # an exponent marked that is larger than one before it, not than all
    broken marks tcu/tfr/VX_tcu_tfr_max_exp.sv '&left_signals' '|left_signals' &&
      netlist marks largest 4 "" && same marks different
    RTL=
    # the contract with a window one bit narrower than the unit's
    value narrow different 4 A=23 ;;
  # built for the 8-bit formats as well
  evaluate8)
    ALL=1 evaluate 8 2 4 fp16 bf16 $EIGHT ;;
  timing8)
    ALL=1 timing time8-4 4 ""
    ALL=1 timing time8-5 5 "" ;;
  value8)
    for lat in 4 5; do
      for f in fp16 bf16 $EIGHT; do ALL=1 value "all_$f-$lat" equal $lat "FMT=$(code $f)"; done
    done ;;
  lanes8)
    ALL=1 netlist lanes8_time timing 4 "LAT=4 LM=1" && same lanes8_time equal 4
    for f in fp16 bf16 $EIGHT; do ALL=1 value "lanes8_$f" equal 4 "FMT=$(code $f) LM=1"; done ;;
  broken8)
    # products of two exponents that cancel taken for no term
    broken cancel tcu/tfr/VX_tcu_tfr_mul_f8.sv 'pre_sum_eq_r && (' '(' && ALL=1 value cancel different 4 FMT=4
    # the smaller product one place too high
    broken shift tcu/tfr/VX_tcu_tfr_mul_f8.sv '{prod_min, 16'"'"'b0} >> shamt_r' '{prod_min, 16'"'"'b0} >> (shamt_r & 5'"'"'h1e)' &&
      ALL=1 value shift different 4 FMT=5
    # E4M3 with IEEE's NaNs
    broken nans tcu/tfr/VX_tcu_tfr_mul_f8.sv "(raw_ea == 5'h0F) && (raw_ma == 3'b111)" "(raw_ea == 5'h0F) && (raw_ma != 3'b000)" &&
      ALL=1 value nans different 4 FMT=4
    # the high bits of an integer c without the borrow of the low ones
    broken borrow tcu/tfr/VX_tcu_fedp_tfr.sv "cval_top[7:1] + 7'(cval_top[0])" 'cval_top[7:1]' && ALL=1 value borrow different 4 FMT=17
    RTL= ;;
  # four words: eight 16-bit products or sixteen 8-bit ones
  parts_wide)
    parts _wide 4 "31 32 39" 31 ;;
  evaluate_wide)
    ALL=1 evaluate _wide 4 4 fp16 bf16 $EIGHT ;;
  timing_wide)
    ALL=1 timing time_wide 4 N=4 ;;
  value_wide)
    for f in fp16 bf16 $EIGHT; do ALL=1 value "wide_$f" equal 4 "N=4 FMT=$(code $f)"; done ;;
  *) echo "no step $s"; ok=0 ;;
  esac
done
[ $ok = 1 ]
