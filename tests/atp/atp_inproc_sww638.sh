#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/native_replay/sww638/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
unset THVM_FOL_VAVATAR
cfg=cfg:sorts=1,select=28,avatar=1,sac=1,lrs=0,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=1,cnf=2,nm=16,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=0,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,vpp.fde=2,tha=2,awr=1:1,vq=1,vavatar=1,acc=0

THVM_TPTP_LANE="$cfg" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
grep -q '^% SZS status Theorem ' "$stage/target.out"
grep -Fq '[TG] active: 251. ~mem2(X0,X1) | tag_list_char(X0) = sF4 | def4(X0,X1)' "$stage/target.trace"
grep -Fq 'def0(sF4,sF6) | def1(sF4,sF6) [resolve 894,171]' "$stage/target.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/target.proof"

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 208 records' "$stage/target.check"
grep -Fq 'final conflict checked: 7 clauses over 6 names' "$stage/target.check"
grep -Fq 'step=f72_nm rule=definition_folding verdict=VALID' "$stage/target.check"
test "$(grep -c 'rule=definition_half verdict=VALID' "$stage/target.check")" = 5

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject omitted f72_nm 's/, f109//'
reject demodulator 'p[0-9]*' '/ | mem2(sF4,sk18) | ~spl8), inference(demodulation,/s/, p1121//'
reject assumption 'p[0-9]*' '/ (mem2(sF4,sk18) | ~spl8), inference(resolution,/s/ | ~spl8//'
reject branch sat_ref 's/, sct34//'
fixture=$root/tests/atp/data/tfa/native_replay/sww638
sed '/^tff(mem_inversion,axiom,/,/^$/s/mem2(W,R1)/mem2(W,R2)/' "$fixture/input" > "$stage/input"
if cmp -s "$stage/input" "$fixture/input"; then
  exit 1
fi
cp "$stage/target.proof" "$stage/changed-original.proof"
check changed-original Unknown
