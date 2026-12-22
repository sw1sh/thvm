#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0
fixture=$root/tests/atp/data/tfa/smt-function.p
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}
reject() {
  sed -e "/^tff($2,/!b" -e "$3" "$stage/enabled.proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$stage/enabled.proof"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown "step=$2 rule="
  grep -F "step=$2 rule=" "$stage/$1.check" | grep -q 'verdict=UNKNOWN'
}
cp "$fixture" "$stage/input"
run ordinary ''
run off ,smt_fun=0
cmp "$stage/ordinary.search" "$stage/off.search"
grep -q '^% SZS status Timeout ' "$stage/off.out"
run enabled ,smt_fun=1
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model arithmetic conflict: step=0 .*core .*(passive)' "$stage/enabled.trace"
check enabled VerifiedGood 'typed step=p32 rule=theory_tautology_sat_conflict verdict=VALID'
grep -q 'proof_formulas=28 proof_declarations=0 proof_unread=0 problem_formulas=6 problem_declarations=7 problem_unread=0' "$stage/enabled.check"
test "$(grep -c 'verdict=VALID' "$stage/enabled.check")" = 28
reject base p32 's/power(base,n)/power(q,n)/'
reject endpoint p32 's/b = a/b = q/'
reject same p32 's/power(base,n)/power(base,$product(2,q))/'
reject argument p32 's/ != n/ != q/'
reject polarity p32 's/b != power/b = power/'
reject output p32 's/b = a/b != a/'
reject theory p32 's/theory(equality)/theory(arithmetic)/'
reject factor p36 's/product(2,q)/product(3,q)/'
reject residual p36 's/r != 0/r != 1/'
reject missing p36 's/ | r != 0//'
sed '/^tff(p37,/s/p35/p34/' "$stage/enabled.proof" > "$stage/permutation.proof"
check permutation VerifiedGood 'step=p37 rule=resolution verdict=VALID'
reject pivot p37 's/p35/p36/'
reject coefficient f3 's/product(2,q)/product(3,q)/'
reject wrongcontext f3 's/power(base/power(q/'
reject name f3 's/b = power/a = power/'
reject final sat_ref 's/, sct8//'

for mutation in context remainder; do
  case $mutation in
    context) sed 's/power(base,n)/power(q,n)/' "$fixture" > "$stage/input" ;;
    remainder) sed 's/r=0/r=1/' "$fixture" > "$stage/input" ;;
  esac
  cp "$stage/input" "$stage/$mutation.input"
  cp "$stage/enabled.proof" "$stage/old-$mutation.proof"
  check "old-$mutation" Unknown 'rule=file verdict=UNKNOWN'
  run "$mutation" ,smt_fun=1
  test ! -s "$stage/$mutation.proof"
  if grep -q 'model arithmetic conflict:' "$stage/$mutation.trace"; then
    exit 1
  fi
done
cp "$fixture" "$stage/input"
echo 'Ground function congruence passed with strict replay and 17 refusal controls'
