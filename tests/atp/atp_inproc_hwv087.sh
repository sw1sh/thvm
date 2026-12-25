#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=24000 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,s2a_formula=1,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=1,fsr=1,bsr=2,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,tha=1,awr=1:1,s2at=5.0,avsq=on,avsqr=4463/131072,vq=1,vavatar=1,acc=0
fixture=$root/tests/atp/data/tfa/native_replay/hwv087
cp "$fixture/input" "$stage/input"
THVM_TPTP_LANE="$cfg" timeout 22 "$solver" --proof --wall=16 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
grep -q '^% SZS status Theorem ' "$stage/target.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/fresh.proof"
fresh() {
  THVM_PROOFCHECK_STEPS=1 timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status VerifiedGood for $1.proof" "$stage/$1.check"
}
fresh fresh
cp "$fixture/proof" "$stage/target.proof"
timeout 14 "$checker" --check --szs "$stage/target.proof" > "$stage/target.check" 2>&1
grep -Fq 'erased TFF verified: 3761 records' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 869 clauses over 648 names (CDCL)' "$stage/target.check"
grep -Fxq '% SZS status VerifiedGood for target.proof' "$stage/target.check"

# Source-level ages change the search and the closing conflict.
THVM_TPTP_LANE="$cfg,awr=1:2" timeout 28 "$solver" --wall=22 "$stage/input" > /dev/null 2> "$stage/plain.trace"
THVM_TPTP_LANE="$cfg,awr=1:2,s2a_source=1" timeout 28 "$solver" --proof --wall=22 "$stage/input" > "$stage/source.out" 2> "$stage/source.trace"
for name in plain source; do
  grep '^\[TG\] active: ' "$stage/$name.trace" > "$stage/$name.search"
done
if cmp -s "$stage/plain.search" "$stage/source.search"; then
  exit 1
fi
grep -q '^% SZS status Theorem ' "$stage/source.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/source.out" > "$stage/source.proof"
fresh source
