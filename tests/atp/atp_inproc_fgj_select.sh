#!/usr/bin/env bash
# Vampire tests ground joinability on the clause its queue selects, by a case
# split over the orders of the clause's variables (src/fol/fgj.c). On RNG130-1
# under the Otter loop in Vampire's generation order, the test the engine ran
# on new clauses before deleted plus(minus(X0),plus(X0,X1)) = X1, Vampire's
# 11th given clause, and kept the commuted copies of the sum under minus that
# Vampire deletes when it selects them.
#
# Usage: tests/atp/atp_inproc_fgj_select.sh [bin/tptp_inproc]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_FOL_TRACE_GIVEN=1
# tools/casc/vstrat.py follow of Vampire's
# lrs+10_32_to=lpo:sp=arity:spb=goal_then_units:nwc=1:fgj=on:bd=all, with the
# time-based limit off so the sequence is the same on every machine.
cfg=cfg:select=9,avatar=1,sac=0,lrs=0,sp=3,spb=3,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=1,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=0,fgj=1,nwc10=10,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,vorder=1,hyp_assume=1,otter_fd=2,otter_fsr=1,lcm=0,drc=1,doe=0,bs_off=1,awr=1:32

THVM_TPTP_LANE="$cfg" timeout 20 "$solver" --wall=6 "$root/tests/atp/data/ueq/RNG130-1.p" 2>&1 >/dev/null |
  grep -F 'active:' | head -30 > "$stage/given" || true
test "$(wc -l < "$stage/given")" -eq 30
sed -n 11p "$stage/given" | grep -Fq ' plus(minus(X0),plus(X0,X1)) = X1 '
sed -n 15p "$stage/given" | grep -Fq ' minus(plus(X0,X1)) = plus(minus(X1),minus(X0)) '
if grep -Fq ' minus(plus(X0,X1)) = minus(plus(X1,X0)) ' "$stage/given"; then
  echo "a ground joinable clause was activated" >&2
  exit 1
fi
echo 'Ground joinability at selection passed'
