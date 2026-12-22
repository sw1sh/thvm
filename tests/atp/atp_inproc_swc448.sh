#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "${3:-$root/tests/atp/data/tfa/native_replay/swc448/input}" "$stage/input"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=60 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:sorts=1,select=14,avatar=1,sp=1,sup=1,discount=1,lpo=1,fsr=1,der=1,age_depth=1,bd_mode=0,nwc10=50,unfold_defs=1,drc=1,bs_off=1,gtg=4,gtgl=2,awr=1:16,thi=2,smt=1,ev=1,tha=1,vorder=1

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 \
    timeout 10 "$solver" --proof --wall=5 "$stage/input" >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" >"$stage/$name.search"
}

# small(X) = v0(X) - 1 stays a rewrite rule for small(X), so the search
# needs no offset cancellation (atp_inproc_offset.sh tests that).
run enabled ''
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'small(X0) = int_sum(v0(X0),int_m1)' "$stage/enabled.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/enabled.out" >"$stage/fresh.p"
# The altered proofs are copies of a saved one, which cancels an offset.
cp "$root/tests/atp/data/tfa/native_replay/swc448/offset" "$stage/enabled.p"

check() {
  local name=$1 status=$2 step=$3
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"
  grep -Fq "$step" "$stage/$name.log"
}
THVM_PROOFCHECK_STEPS=1 check fresh VerifiedGood 'verified: '
check enabled VerifiedGood 'typed step=p57 rule=polynomial_evaluation verdict=VALID'
grep -q 'proof_formulas=36 proof_declarations=1 proof_unread=0 problem_formulas=8 problem_declarations=7 problem_unread=0' "$stage/enabled.log"
test "$(grep -c 'verdict=VALID' "$stage/enabled.log")" = 36

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/enabled.p" >"$stage/$name.p"
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}
reject offset p57 polynomial_evaluation 's/\$sum(87,/$sum(89,/'
reject head p57 polynomial_evaluation 's/small(X0)/fast(X0)/'
reject coefficient p57 polynomial_evaluation 's/\$product(100,/$product(99,/'
reject wrong_parent p57 polynomial_evaluation 's/p56,/p44,/'
reject premise p58 demodulation 's/p57,/p56,/'
reject closed p59 evaluation 's/p58,/p41,/'
echo 'SWC448_1 integer offset cancellation passed'
