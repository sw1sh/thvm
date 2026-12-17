#!/usr/bin/env bash
# Vampire's limited-resource strategy under its generation order. Vampire
# updates the age and weight limits as clauses leave the unprocessed queue
# (every 50 pops while a limit holds), drops a new clause past every limit
# before simplifying it, and does not build a superposition whose weight
# must pass the limit. Under Vampire's L01 strategy on GRP718-1 both
# happen within the first seconds: many limit updates, many drops. The old
# cadence updated every 256 given clauses and spared every clause marked as
# a goal or hypothesis descendant, so it dropped none.
#
# Usage: tests/atp/atp_inproc_lrs_vgen.sh [bin/tptp_inproc]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_TPTP_TRACE=1
# tools/casc/vstrat.py follow of Vampire's
# lrs+10_5_sil=64000:tgt=ground:sp=unary_first:kmz=on:lwlo=on:lrd=on:i=32929:gtgl=4:kws=precedence:bd=all:gtg=exists_all
cfg=cfg:select=9,avatar=1,sac=0,lrs=1,lrs_joint=2,lrs_weight_only=1,lrs_admission=1,lrs_retroactive=1,sp=5,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,kmz=1,age_depth=1,fd_mode=0,bd_mode=0,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,vorder=1,hyp_assume=1,otter_fd=2,otter_fsr=1,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,gtg=3,gtgl=4,awr=1:5

THVM_TPTP_LANE="$cfg" timeout 30 "$solver" --wall=4 "$root/tests/atp/data/ueq/GRP718-1.p" \
  > "$stage/out" 2> "$stage/trace" || true
updates=$(grep -c '^tptp clausal LRS joint: ' "$stage/trace" || true)
dropped=$(sed -n 's/^tptp clausal LRS cfg: admission=[0-9]* dropped=\([0-9]*\) .*/\1/p' "$stage/trace" | tail -1)
test "$updates" -ge 10
test "${dropped:-0}" -ge 1000
echo "LRS under the Vampire order passed ($updates updates, $dropped dropped)"
