#!/usr/bin/env bash
# The saved certificate is replayed by native_tff_itp331.sh. Search order may
# change, so this gate checks a fresh proof instead of comparing bytes.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=3,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=9,age_depth=1,fd_mode=0,bd_mode=0,fgj=0,nwc10=5,input_eq_resolution=1,sos=0,unfold_defs=0,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.updr=1,gtg=3,awr=1:1,vq=1,vavatar=1,acc=0,tfa_fsine=1/0/4/0,otter_fd=2,thsq=on,urr_tags=3,norm_ineq=1
fixture=$root/tests/atp/data/tfa/native_replay/itp331
cp "$fixture/input" "$stage/input"
THVM_TPTP_LANE="$cfg" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
grep -q '^% SZS status Theorem ' "$stage/target.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/target.proof"
timeout 14 "$checker" --check --szs "$stage/target.proof" > "$stage/target.check" 2>&1
grep -Eq 'erased TFF verified: [1-9][0-9]* records' "$stage/target.check"
grep -Eq 'AVATAR final conflict checked: [1-9][0-9]* clauses' "$stage/target.check"
grep -Fxq '% SZS status VerifiedGood for target.proof' "$stage/target.check"
