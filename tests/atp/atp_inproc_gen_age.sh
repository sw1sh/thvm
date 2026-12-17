#!/usr/bin/env bash
# A generating rule's conclusion has its premises' ages plus one, whatever
# became of the premises since. On GRP729-1 under the Otter loop in Vampire's
# generation order, a conclusion stored earlier in an activation simplifies a
# premise away before a later conclusion of the same activation is stored.
# That conclusion once took the retired premise's age 0, as a simplification
# would, and the age queue selected it as the 13th given clause, ahead of the
# input clauses.
#
# Usage: tests/atp/atp_inproc_gen_age.sh [bin/tptp_inproc]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_FOL_TRACE_GIVEN=1
# tools/casc/vstrat.py follow of Vampire's
# lrs+10_5_tgt=ground:sp=unary_first:kmz=on:kws=precedence:bd=all:gtgl=4:gtg=exists_all,
# with the time-based limit off so the sequence is the same on every machine.
cfg=cfg:select=9,avatar=1,sac=0,lrs=0,sp=5,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,kmz=1,age_depth=1,fd_mode=0,bd_mode=0,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,vorder=1,hyp_assume=1,otter_fd=2,otter_fsr=1,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,gtg=3,gtgl=4,awr=1:5

THVM_TPTP_LANE="$cfg" timeout 20 "$solver" --wall=4 "$root/tests/atp/data/ueq/GRP729-1.p" 2>&1 >/dev/null |
  grep -F 'active:' | head -40 > "$stage/given" || true
test "$(wc -l < "$stage/given")" -ge 14
derived='mult(X0,mult(X1,X2)) = rd(mult(mult(X0,X1),X2),asoc(X0,X1,X2))'
if grep -F " $derived " "$stage/given" | grep -Fq ',a:0,'; then
  echo "a derived clause was selected with age 0" >&2
  exit 1
fi
sed -n 13p "$stage/given" | grep -Fq ' mult(mult(X0,X1),X2) = mult(X0,mult(X1,mult(X2,asoc(X0,X1,X2)))) '
echo 'Generated clause age passed'
