#!/usr/bin/env bash
# Under sos=on the axioms are active before the first given clause, in the
# order of the clause list, but a leaf of the index that holds more than five
# of them gives them by clause number: the clauses of one formula are numbered
# from its last conjunct and listed from its first.
#
# Usage: tests/atp/atp_inproc_sos_order.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input" <<'P'
fof(parts, axiom, ! [X] : (i(X, X) => (a(X) & b(X) & c(X) & d(X) & e(X) & f(X)))).
fof(goal, conjecture, ~ i(k, k)).
P
# dis+10_1_to=kbo:sos=on:av=off:fsr=off:updr=off
cfg=cfg:select=10,lma=1,avatar=0,sac=0,lrs=0,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=1,cnf=4,nm=8,goal_tier=-1,sine=-1,lpo=0,max_lits=255,fsr=0,bsr=0,urr=0,der=0,cond=0,bce=0,no_br=0,rev_pol=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=2,unfold_defs=0,tgt=0,vq=1,vorder=2,hyp_assume=1,otter_fd=2,lcm=0,drc=1,doe=0,bs_off=1,vpp.fde=1,vpp.erd=1,updr_off=1,awr=1:1
THVM_TPTP_LANE="$cfg" THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_ATP_VERBOSE=1 \
  timeout 12 "$solver" --wall=4 "$tmp/input" > "$tmp/trace" 2>&1 || true
listed=$(sed -n 's/^\[TP\] final: [0-9]*\. \([a-f]\)(X0) .*/\1/p' "$tmp/trace" | tr -d '\n')
numbers=$(sed -n 's/^\[TP\] final: \([0-9]*\)\. \([a-f]\)(X0) .*/\1 \2/p' "$tmp/trace" | sort -n | sed 's/.* //' | tr -d '\n')
made=$(sed -n 's/^\[TN\] new: \([a-f]\)(k) .*/\1/p' "$tmp/trace" | tr -d '\n')
if [ "${#made}" != 6 ] || [ "$listed" = "$numbers" ] || [ "$made" != "$numbers" ]; then
  cut -c1-200 "$tmp/trace" | head -50 >&2
  echo "sos order: listed $listed, numbered $numbers, concluded $made" >&2
  exit 1
fi
echo 'inproc sos order: ok'
