#!/usr/bin/env bash
# Under evaluation=force Vampire keeps the theory axioms as they are but
# evaluates their split components, so commutativity leaves the search. Kept,
# it rewrites a sum such as f(k) + m, where the heavier summand was read first,
# against the order that evaluation gives it, without end.
#
# Usage: tests/atp/atp_inproc_axiom_component.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input.p" <<'P'
tff(p_type, type, p: $int > $o).
tff(f_type, type, f: $int > $int).
tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(c_type, type, c: $int).
tff(d_type, type, d: $int).
tff(e_type, type, e: $int).
tff(h1, axiom, $sum(a, b) = c).
tff(h2, axiom, $sum(d, a) = e).
tff(h3, axiom, $sum(f(d), b) = f(e)).
tff(h4, axiom, $sum(d, f(e)) = f(c)).
tff(k_type, type, k: $int).
tff(m_type, type, m: $int).
tff(h8, axiom, $sum(f(k), m) = f(f(c))).
tff(h5, axiom, ! [X: $int] : (p(X) => p(f(X)))).
tff(h6, axiom, p(c) | p(f(e))).
tff(h7, axiom, ~ p(f(e))).
tff(goal, conjecture, p(d)).
P
# lrs+10_40_anc=all:to=kbo:tgt=ground:sas=z3:thi=overlap:thitd=on:nm=0:ev=force
lane=cfg:select=28,lma=1,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,cnf=4,nm=0,goal_tier=-1,sine=-1,lpo=0,max_lits=255,fsr=1,bsr=0,urr=0,der=0,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=0,tgt=0,vq=1,vorder=2,hyp_assume=1,otter_fd=2,otter_fsr=1,split_entry=1,lcm=0,drc=1,doe=0,bs_off=1,vavatar=1,vav_queue=1,vav_fsr=1,anc=3,add=2,vpp.tgt=1,vpp.fde=1,vpp.updr=1,vpp.erd=1,thi=4,thitd=1,smt=2,ev=1,awr=1:40
THVM_TPTP_LANE=$lane THVM_FOL_TRACE_NEW=1 THVM_FOL_TRACE_GIVEN=1 timeout 12 "$solver" --wall=4 "$tmp/input.p" 2>&1 | head -c 20000000 > "$tmp/out" || true
fail() {
  grep -a . "$tmp/out" | cut -c1-200 | head -120 >&2
  echo "axiom component: $1" >&2
  exit 1
}
id=$(sed -n 's/^\[TG\] back: int_sum(X0,X1) = int_sum(X1,X0) .*{id:\([0-9]*\),.*/\1/p' "$tmp/out" | head -1)
[ -n "$id" ] || fail 'no component of commutativity'
! grep -aEq "\[demod [0-9]*,?$id\]" "$tmp/out" || fail 'commutativity rewrites'
echo 'inproc axiom component: ok'
