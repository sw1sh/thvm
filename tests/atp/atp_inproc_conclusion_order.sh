#!/usr/bin/env bash
# Vampire builds every conclusion of a given clause and then simplifies them
# from the last one back. Under the Otter loop a retained conclusion
# simplifies the ones still waiting, so the order decides what survives. On
# GRP718-1 the given clause mult(i(X0),mult(X0,X1)) = X1 yields
# ld(X1,X0) = mult(i(X1),X0) and then mult(i(unit),X0) = X0. Taken first to
# last, the first rewrites the second to ld(unit,X0) = X0 and that to a
# tautology. Taken last first, the second is retained and is the 16th given
# clause, as in Vampire's run of the same strategy.
#
# Usage: tests/atp/atp_inproc_conclusion_order.sh [bin/tptp_inproc]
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

THVM_TPTP_LANE="$cfg" timeout 20 "$solver" --wall=4 "$root/tests/atp/data/ueq/GRP718-1.p" 2>&1 >/dev/null |
  grep -F 'active:' | head -40 > "$stage/given" || true
test "$(wc -l < "$stage/given")" -ge 18
sed -n 14p "$stage/given" | grep -Fq ' mult(i(X0),mult(X0,X1)) = X1 '
sed -n 15p "$stage/given" | grep -Fq ' i(i(X0)) = X0 '
sed -n 16p "$stage/given" | grep -Fq ' mult(i(unit),X0) = X0 '
sed -n 17p "$stage/given" | grep -Fq ' unit = i(unit) '
sed -n 18p "$stage/given" | grep -Fq ' unit = mult(X0,i(X0)) '
echo 'Conclusion order passed'
