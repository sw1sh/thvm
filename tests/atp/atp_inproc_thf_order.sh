#!/usr/bin/env bash
# Separate the passive order and inference order on the same comprehension input.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/inproc_lanes/NUM636^1.p" "$stage/input"
unset THVM_FOL_VGEN_UNIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1000
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=15
check() {
  timeout 20 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  if grep -q '^\[TG\] active:' "$stage/$1.check"; then
    echo "Internal proof search during replay of $1" >&2
    exit 1
  fi
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -9 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$3" "$stage/$1.proof" > "$stage/$2.proof"
  if cmp -s "$stage/$1.proof" "$stage/$2.proof"; then
    echo "Missing mutation $2" >&2
    exit 1
  fi
  check "$2" Unknown
}
for mode in 00 01 20; do
  THVM_ATP_FOF_SAT=2000 THVM_TPTP_LANE=vamp-n10 THVM_ATP_THF_COMPREHENSION=1 THVM_FOL_VQ=${mode:0:1} THVM_FOL_VGEN=${mode:1:1} \
    timeout 14 "$solver" --proof --wall=9 "$stage/input" > "$stage/$mode.out" 2> "$stage/$mode.trace"
  grep -q '^% SZS status Theorem ' "$stage/$mode.out"
  grep '^\[TP\] final' "$stage/$mode.trace" > "$stage/$mode.input"
  cmp "$stage/00.input" "$stage/$mode.input"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$mode.out" > "$stage/$mode.proof"
  check "$mode" VerifiedGood
done
# A saved proof of this search holds the steps the edits below need.
cp "$root/tests/atp/data/inproc_lanes/NUM636^1.factoring" "$stage/01.proof"
check 01 VerifiedGood
grep -q 'inference(factoring,' "$stage/01.proof"
grep -q 'THF AVATAR witness matched: f11_sk' "$stage/20.check"
grep -q 'THF AVATAR witness matched: f1_sk' "$stage/20.check"
reject 01 side '/^cnf(p33,/s/ | ~esti(n_1,X0)//'
reject 01 wrong_factor '/^cnf(p33,/s/esti(sk0(X0),X0)/esti(n_1,X0)/'
reject 01 alias '/^cnf(p33,/s/~esti(n_1,X0)/~esti(n_1,Y)/'
reject 01 wrong_parent '/^cnf(p33,/s/\[c2\]/[c3]/'
reject 01 unknown '/^cnf(p33,/s/inference(factoring,/inference(unsupported_factoring,/'
reject 01 eq_tag '/^fof(f20,/s/= eq_nat_o(X1)/= not_nat_o(X1)/'
reject 01 self_superposition '/ inference(superposition,/s/tag_nat(X0) = tag_nat(X1) | ~app/tag_nat(X0) = tag_nat(X2) | ~app/'
reject 01 split_disjunct '/^fof(sdef36,/s/tag_nat(X0) = x/tag_nat(X0) = n_1/'
reject 20 constant '/^fof(f6,/s/k_nat_o(ff)/k_nat_o(tt)/'
reject 20 constant_sign '/^fof(f6,/s/~ (app_nat_o/(app_nat_o/'
reject 20 constant_name '/^fof(f6,/s/\[k_nat_o\]/[other]/'
reject 20 tag '/^fof(f16,/s/= k_nat_o(X1)/= not_nat_o(X1)/'
reject 20 tag_name '/^fof(f17,/s/\[tag_fn_nat_o\]/[tag_nat]/'
reject 20 guard '/^fof(f11,/s/tag_nat(X1) = X1/tag_nat(X1) != X1/'
reject 20 ext '/^fof(f11,/s/app_nat_o(G,X1)/app_nat_o(F,X1)/'
reject 20 ext_role '/^fof(f11,/s/introduced(theory_axiom, \[\])/introduced(definition)/'
reject 20 witness '/^fof(f11_sk,/s/sk1(F,G)/sk1(G,F)/g'
reject 20 duplicate '/^fof(f11_sk,/s/\[sk1\]/[sk0]/'
reject 20 component '/^cnf(p5558,/s/\[sdef93\]/[sdef91]/'
reject 20 missing '/^cnf(p5558,/s/ | ~spl93//'

# Following fresh guarded units immediately changes the order of the
# combined search; the disabled and absent settings search alike.
export THVM_TPTP_LANE=vamp-n10 THVM_ATP_THF_COMPREHENSION=1 THVM_FOL_VQ=2 THVM_FOL_VGEN=1
for mode in default off follow; do
  case $mode in
    off) export THVM_FOL_VGEN_UNIT=0 ;;
    follow) export THVM_FOL_VGEN_UNIT=1 ;;
  esac
  timeout 14 "$solver" --proof --wall=9 "$stage/input" > "$stage/$mode.out" 2> "$stage/$mode.trace"
  grep '^\[TP\] final' "$stage/$mode.trace" > "$stage/$mode.input"
  cmp "$stage/00.input" "$stage/$mode.input"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$mode.trace" > "$stage/$mode.search"
done
cmp "$stage/default.search" "$stage/off.search"
grep -q '^% SZS status Theorem ' "$stage/default.out"
grep -q '^% SZS status Theorem ' "$stage/follow.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/follow.out" > "$stage/follow.proof"
# The name of the step with this clause.
step() {
  local id
  id=$(awk -v c=" $1, inference(" 'index($0, c) { sub(/^cnf\(/, ""); sub(/,.*/, ""); print; exit }' "$stage/follow.proof")
  test -n "$id" || { echo "No step $1" >&2; exit 1; }
  echo "$id"
}
all=$(step '(~app_nat_o(eq_nat_o(x),X0) | ~spl51)')
one=$(step '(app_nat_o(eq_nat_o(x),n_1) | ~spl52)')
refl=$(step 'app_nat_o(eq_nat_o(X0),X0)')
same=$(step 'tag_nat(X0) = x | ~app_nat_o(eq_nat_o(x),X0)')
none=$(step '($false | ~spl51)')
tag=$(step '(tag_nat(n_1) = x | ~spl52)')
range=$(step '(esti(n_1,setof(not_nat_o(eq_nat_o(x)))))')
grep -q "guarded-unit: id:${all#p} side:${refl#p} lits:0" "$stage/follow.trace"
grep -q "guarded-unit: id:${one#p} side:${same#p} lits:1" "$stage/follow.trace"
grep -Fq "[$all, $refl]" "$stage/follow.proof"
grep -Fq "[$one, $same]" "$stage/follow.proof"
check follow VerifiedGood
reject follow missing_guard "/^cnf($none,/s/ | ~spl51//"
reject follow added_guard "/^cnf($none,/s/~spl51/~spl51 | ~spl52/"
reject follow wrong_guard "/^cnf($tag,/s/~spl52/~spl51/"
reject follow wrong_unit "/^cnf($none,/s/$refl/$same/"
reject follow wrong_side "/^cnf($tag,/s/$same/$refl/"
reject follow false_kind "/^cnf($tag,/s/resolution/superposition/"
reject follow wrong_branch "/^cnf($range,/s/sdef52/sdef51/"
reject follow lost_parent '/^cnf(sat_ref,/s/, sct12//'
reject follow dropped_literal "/^cnf($refl,/s/(X0),X0/(X0),n_1/"
reject follow second_guard '/^cnf(p[0-9]*, plain, (\$false | ~spl18 | ~spl61)/s/ | ~spl61//'
reject follow false_pivot '/^cnf(p[0-9]*, plain, (x != x | x = tag_nat/s/x != x/n_1 != x/'
