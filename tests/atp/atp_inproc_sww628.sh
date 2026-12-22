#!/usr/bin/env bash
# The saved certificate is replayed by native_tff_sww628.sh. Search order may
# change, so this gate checks a fresh proof instead of comparing bytes.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/native_replay/sww628/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=560 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=1,fsr=1,bsr=0,urr=3,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=2,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,gtg=2,awr=1:1,tha=1,tfa_simple=1,int_bijection=3,vq=1,vavatar=1,acc=0
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -Fq 't2tb(tb2t(X0)) = X0 [input]' "$stage/$1.trace"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fq 'erased TFF simple evaluation bijection=3' "$stage/$1.check"
  # The closing step is a resolution, the rule the fixture was saved for.
  last=$(grep -E '^(cnf|fof|tff)\(' "$stage/$1.proof" | tail -1 | sed -E 's/^[a-z]+\(([^,]*),.*/\1/')
  grep -Fq "step=$last rule=resolution verdict=VALID" "$stage/$1.check"
  grep -Eq 'erased TFF verified: [1-9][0-9]* records' "$stage/$1.check"
  grep -Fxq "% SZS status VerifiedGood for $1.proof" "$stage/$1.check"
}
run growth ''
run sine ',tfa_fsine=1/2/0/0'
