#!/bin/bash
# prove.sh [STEP...]: prove Vortex's fused dot product, the half-precision unit of its tensor core, against its written
# contract and its latency (docs/research/rtl.md).  Without arguments it runs every step.
#
# The source is fetched at the pinned commit into $VORTEX (default external/vortex); netlists and logs go to $BUILD.
# Needs yosys with read_slang built in, yosys-abc, bitwuzla and python3 on PATH (the OSS CAD Suite of 2026-12-25).  Prints one line per
# statement and exits 1 unless every statement ends as expected.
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
# With WORDS=1 NAME.smt2 instead, whose operations are on words.
netlist() {
  local n=$1 top=$2 lat=$3 p=$4 r=${RTL:-$V/hw/rtl} g= out
  shift 4
  for x in $p; do g="$g -G $x"; done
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

# never NAME TOP: the output `bad` of NAME.smt2 is never 1, the five signs `s` one case at a time.
never() {
  local n=$1 top=$2 t0=$SECONDS got
  { echo '(set-logic QF_BV)'
    cat "$B/$n.smt2"
    echo "(declare-const st |${top}_s|) (assert (|${top}_n bad| st))"
    for i in $(seq 0 31); do
      echo "(push 1) (assert (= (|${top}_n s| st) (_ bv$i 5))) (check-sat) (pop 1)"
    done; } > "$B/$n.query.smt2"
  timeout "$LIMIT" bitwuzla "$B/$n.query.smt2" > "$B/$n.out" 2>&1
  got="$(grep -c '^unsat' "$B/$n.out") of 32 cases"
  echo "$n: equal in $got ($((SECONDS - t0)) s)"
  [ "$got" = "32 of 32 cases" ] || ok=0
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
steps=${*:-evaluate small timing value valuebf latency5 lanes broken}
for s in $steps; do
  case $s in
  evaluate)
    netlist unit unit 4 "" && netlist spec16 spec16 4 "" && netlist specbf specbf 4 "" && netlist mul mul 4 "" &&
      python3 "$HERE/evaluate.py" "$B/unit.aig" "$B/spec16.aig" "$B/specbf.aig" "$B/mul.aig" || ok=0 ;;
  small)
    netlist count count 4 "" && same count equal
    netlist csa42_30 csa42 4 N=30 && same csa42_30 equal
    netlist csa42_31 csa42 4 N=31 && same csa42_31 equal
    netlist tree tree 4 "" "$S/csa_42.sv" && same tree equal
    netlist acc acc 4 "" "$S/csa_tree_pass.sv" && same acc equal
    WORDS=1 netlist sum sum 4 "" && never sum sum ;;
  timing)
    netlist timing4 timing 4 LAT=4 && same timing4 equal 4 && same timing4 different 3 && same timing4 different 5 ;;
  value)
    netlist value4_fp16 value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same value4_fp16 equal 4 ;;
  valuebf)
    netlist value4_bf16 value 4 "LAT=4 BF16=1" "$S/wallace_mul.sv" "$S/csa_tree.sv" && same value4_bf16 equal 4 ;;
  latency5)
    netlist timing5 timing 5 LAT=5 && same timing5 equal 5 && same timing5 different 4 && same timing5 different 6
    netlist value5_fp16 value 5 LAT=5 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same value5_fp16 equal 5
    netlist value5_bf16 value 5 "LAT=5 BF16=1" "$S/wallace_mul.sv" "$S/csa_tree.sv" && same value5_bf16 equal 5 ;;
  lanes)
    netlist lanes_time timing 4 "LAT=4 LM=1" && same lanes_time equal 4
    netlist lanes_fp16 value 4 "LAT=4 LM=1" "$S/wallace_mul.sv" "$S/csa_tree.sv" && same lanes_fp16 equal 4
    netlist lanes_bf16 value 4 "LAT=4 LM=1 BF16=1" "$S/wallace_mul.sv" "$S/csa_tree.sv" && same lanes_bf16 equal 4 ;;
  broken)
    # a sticky bit from a shift that loses nothing
    broken sticky tcu/tfr/VX_tcu_tfr_align.sv 'shift_lo[i] > SHIFT_W' 'shift_lo[i] >= SHIFT_W' &&
      netlist sticky value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same sticky different 4
    # ties always up
    broken ties tcu/tfr/VX_tcu_tfr_norm_round.sv 'guard_bit && (sticky_bit || lsb_bit)' 'guard_bit' &&
      netlist ties value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same ties different 4
    # subnormal results on a grid one place off
    broken grid tcu/tfr/VX_tcu_fedp_tfr.sv "\$signed(EXP_W'(129))" "\$signed(EXP_W'(128))" &&
      netlist grid value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same grid different 4
    # negations without their added ones
    broken ones tcu/tfr/VX_tcu_tfr_acc.sv "WO'(fp_neg_count)" "WO'(1'b0)" &&
      netlist ones value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same ones different 4
    # infinity times zero not a NaN
    broken infzero tcu/tfr/VX_tcu_tfr_mul_f16.sv 'nan_in | inf_z;' 'nan_in;' &&
      netlist infzero value 4 LAT=4 "$S/wallace_mul.sv" "$S/csa_tree.sv" && same infzero different 4
    # the exponent of the next inputs, one register early
    broken early tcu/tfr/VX_tcu_fedp_tfr.sv '$signed(s2_max_exp) -' '$signed(s1_max_exp) -' &&
      netlist early timing 4 LAT=4 && same early different 4
    # a carry lost in the compressor, and an operand counted twice in the tree
    broken carry libs/VX_csa_42.sv '(x1 & x2) | (x2 & x3) | (x1 & x3)' '(x1 & x2) | (x2 & x3)' &&
      netlist carry csa42 4 N=30 && same carry different
    broken twice libs/VX_csa_tree.sv '.d(WI'"'"'(operands[OP_B_IDX]))' '.d(WI'"'"'(operands[OP_A_IDX]))' &&
      netlist twice tree 4 "" "$S/csa_42.sv" && same twice different
    RTL=
    # the contract with a window one bit narrower than the unit's
    netlist narrow value 4 "LAT=4 A=23" "$S/wallace_mul.sv" "$S/csa_tree.sv" && same narrow different 4 ;;
  *) echo "no step $s"; ok=0 ;;
  esac
done
[ $ok = 1 ]
