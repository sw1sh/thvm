#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/native_replay/sww664/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=28,avatar=1,sac=0,lrs=1,sp=6,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=1,bs_off=1,norm_ineq=1,awr=1:1,vq=1,vavatar=1,acc=0,int_bijection=2,otter_fd=1,tfa_simple=1,ev_keep=1
THVM_TPTP_LANE="$cfg" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
grep -q '^% SZS status Theorem ' "$stage/target.out"
grep -Fq 'int_neg(int_sum(X0,int_neg(X1))) = int_sum(int_neg(X0),X1) [paramod 178,177] {id:335,' "$stage/target.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/target.proof"
cmp "$root/tests/atp/data/tfa/native_replay/sww664/proof" "$stage/target.proof"
timeout 14 "$checker" --check --szs "$stage/target.proof" > "$stage/target.check" 2>&1
grep -Fq 'step=p335 rule=superposition verdict=VALID' "$stage/target.check"
grep -Fq 'step=p3530_f4 rule=demodulation verdict=VALID' "$stage/target.check"
grep -Fq 'erased TFF verified: 175 records' "$stage/target.check"
grep -Fxq '% SZS status VerifiedGood for target.proof' "$stage/target.check"
