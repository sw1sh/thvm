#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
cp "$root/tests/atp/data/tfa/native_replay/sww641/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=0,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=1,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=1,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=2,tha=1,ev=3,awr=1:1,fsine=1/0/0/0,tfa_simple=1,int_bijection=2,vq=1,vavatar=1,acc=0,sel_untag=1
THVM_TPTP_LANE="$cfg" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
grep -q '^% SZS status Theorem ' "$stage/target.out"
# Clause numbers vary with the search.
grep -Eq 'sF6 = app2\(sF38,sF21\) <- \(41\) \[resolve [0-9]+,1\]' "$stage/target.trace"
grep -Eq 'sF40 = app2\(sF38,sF20\) <- \(49\) \[paramod [0-9]+,[0-9]+\]' "$stage/target.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/target.proof"
erased target.proof native_replay/sww641/proof
timeout 14 "$checker" --check --szs "$stage/target.proof" > "$stage/target.check" 2>&1
grep -Fq 'step=p343 rule=evaluation verdict=VALID' "$stage/target.check"
grep -Fq 'step=p66 rule=function_definition_unfolding verdict=VALID' "$stage/target.check"
grep -Fq 'erased TFF verified: 212 records' "$stage/target.check"
grep -Fxq '% SZS status VerifiedGood for target.proof' "$stage/target.check"

THVM_TPTP_LANE="${cfg/ev=3/ev=2}" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/sorted.out" 2> "$stage/sorted.trace"
grep -q '^% SZS status Theorem ' "$stage/sorted.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/sorted.out" > "$stage/sorted.proof"
erased sorted.proof native_replay/sww641/sorted
timeout 14 "$checker" --check --szs "$stage/sorted.proof" > "$stage/sorted.check" 2>&1
grep -Fq 'erased TFF verified: 216 records' "$stage/sorted.check"
grep -Fxq '% SZS status VerifiedGood for sorted.proof' "$stage/sorted.check"
