#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/sos-normalized.p" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:select=14,avatar=0,sup=1,smt=1,tha=1,discount=1,fsr=0,bs_off=1,unfold_defs=0,awr=1:1

run() {
  THVM_TPTP_LANE="$cfg,sos=$2,norm_ineq=$3" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.p"
}

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.check"
}

# The chain makes the final resolution run in saturation, beyond the typed prepass.
run ordinary 2 1
grep -q '^% SZS status Timeout ' "$stage/ordinary.out"
grep -q '\[inequality_normalization .*step:0,nSel:1,' "$stage/ordinary.trace"
run raw 3 0
grep -q '^% SZS status Theorem ' "$stage/raw.out"
! grep -q 'inequality_normalization' "$stage/raw.p"
check raw VerifiedGood
run active 3 1
grep -q '^% SZS status Theorem ' "$stage/active.out"
grep -q '\[inequality_normalization .*step:0,nSel:2,' "$stage/active.trace"
grep -Fq '[TN] new: int_less(int_0,int_sum(int_0,int_neg(int_1))) [resolve ' "$stage/active.trace"
check active VerifiedGood
grep -Fq 'rule=inequality_normalization verdict=VALID' "$stage/active.check"
grep -Fq 'rule=evaluation verdict=VALID' "$stage/active.check"
sed '/inference(inequality_normalization,/s/\$uminus(X0)/X0/' "$stage/active.p" > "$stage/changed.p"
! cmp -s "$stage/active.p" "$stage/changed.p"
check changed Unknown
sed 's/\$less(X,0)/$less(X,2)/' "$root/tests/atp/data/tfa/sos-normalized.p" > "$stage/input"
check active Unknown
echo 'Normalized active background selection and strict replay passed'
