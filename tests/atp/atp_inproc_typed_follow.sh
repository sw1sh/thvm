#!/usr/bin/env bash
# What Vampire reads off a typed problem before and while it searches:
# - an axiom of the problem file goes before an included one of the same
#   weight and age,
# - goal guessing sees $difference, which is written with $sum afterwards,
# - numerals and predicates weigh 1 whatever kbo_weight_scheme says,
# - evaluation=cautious leaves a comparison of numerals until it is selected,
#   and a sum whose order alone would change for good,
# - a clause that a theory axiom rewrote is no theory axiom: evaluation can
#   show it true, and then it generates nothing,
# - nor does a premise whose evaluated form is smaller, though the form is
#   rewritten in its turn,
# - forced evaluation takes the conclusions of one activation last first, and
#   the first one decides how their sums are written.
#
# Usage: tests/atp/atp_inproc_typed_follow.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
fail() {
  head -60 "$tmp/trace" | cut -c1-300 >&2
  echo "typed follow: $1" >&2
  exit 1
}
# dis+10_1_to=kbo:tha=off:av=off:fsr=off:updr=off
base=cfg:select=10,lma=1,avatar=0,sac=0,lrs=0,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=1,cnf=4,nm=8,goal_tier=-1,sine=-1,lpo=0,max_lits=255,fsr=0,bsr=0,urr=0,der=0,cond=0,bce=0,no_br=0,rev_pol=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=0,tgt=0,vq=1,vorder=2,hyp_assume=1,otter_fd=2,lcm=0,drc=1,doe=0,bs_off=1,vpp.fde=1,vpp.erd=1,updr_off=1,tha=1,awr=1:1
run() {   # OPTIONS
  TPTP="$tmp" THVM_TPTP_LANE="$base,$1" THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_ATP_VERBOSE=1 timeout 12 "$solver" --wall=4 "$tmp/input.p" > "$tmp/trace" 2>&1 || true
}

echo 'tff(i1, axiom, q(c)).' > "$tmp/base.ax"
cat > "$tmp/input.p" <<'P'
tff(c_type, type, c: $int).
tff(a_type, type, a: $int).
tff(p_type, type, p: $int > $o).
tff(q_type, type, q: $int > $o).
include('base.ax').
tff(m1, axiom, p(a)).
tff(goal, conjecture, p(c) & q(a)).
P
run ev=1
first=$(grep -a '^\[TG\] active: ' "$tmp/trace" | grep -aE ' (p\(a\)|q\(c\)) ' | head -1 || true)
case "$first" in *' p(a) '*) ;; *) fail "an included axiom goes before one of the problem: $first" ;; esac

cat > "$tmp/input.p" <<'P'
tff(g_type, type, g: $int > $int).
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(h1, axiom, ! [X: $int] : (q(X) => $sum(X, 1) = g(X))).
tff(h2, axiom, ! [X: $int] : (r(X) => $difference(X, 1) = g(X))).
tff(h3, axiom, ! [X: $int] : (q(g(X)) | r(1))).
tff(goal, conjecture, ? [X: $int] : (q(X) & r(X))).
P
run ev=1,gtg=4
grep -aq '^\[TP\] final: .*int_sum(X0,int_1).*{goal:1}' "$tmp/trace" || fail 'the only $sum of the input is not guessed a goal'

cat > "$tmp/input.p" <<'P'
tff(f_type, type, f: ($int * $int) > $int).
tff(g_type, type, g: $int > $int).
tff(a_type, type, a: $int).
tff(p_type, type, p: ($int * $int * $int) > $o).
tff(h1, axiom, p(f(a, 7), g(a), 7)).
tff(goal, conjecture, p(a, a, 7)).
P
run ev=1,kws=8
grep -aq '^\[TG\] predicates: p/3:1$' "$tmp/trace" || fail 'a predicate has a weight of its own'
functions=$(grep -a -m1 '^\[TG\] functions:' "$tmp/trace") || fail 'no weights'
for weight in int_7/0:1 a/0:5 g/1:4 f/2:1; do
  case " $functions " in *" $weight "*) ;; *) fail "no $weight in $functions" ;; esac
done

cat > "$tmp/input.p" <<'P'
tff(a_type, type, a: $int).
tff(p_type, type, p: $int > $o).
tff(h1, axiom, ~ $less(3, 5) | p(a)).
tff(goal, conjecture, p(7)).
P
run ev=2
grep -aq '^\[TG\] active: .*~int_less(int_3,int_5)' "$tmp/trace" || fail 'cautious evaluation did not wait'
grep -aq '^\[TG\] active: [0-9]*\. p(a) .*,a:0,' "$tmp/trace" || fail 'the evaluated clause did not come, or came with a higher age'
run ev=1
! grep -aq '^\[TG\] active: .*~int_less(int_3,int_5)' "$tmp/trace" || fail 'forced evaluation waited'

cat > "$tmp/input.p" <<'P'
tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(p_type, type, p: $int > $o).
tff(r_type, type, r: $int > $o).
tff(h1, axiom, r($sum(b, a))).
tff(goal, conjecture, p($sum(a, b))).
P
run ev=2
for sum in 'r(int_sum(b,a))' '~p(int_sum(a,b))'; do
  grep -aFq " $sum " <(grep -a '^\[TG\] active: ' "$tmp/trace") || fail "no $sum"
done
! grep -aq 'polynomial_evaluation' "$tmp/trace" || fail 'cautious evaluation rewrote the order of a sum'
run ev=1
grep -aq 'polynomial_evaluation' "$tmp/trace" || fail 'forced evaluation left two orders of one sum'

cat > "$tmp/input.p" <<'P'
tff(a_type, type, a: $int).
tff(p_type, type, p: $int > $o).
tff(r_type, type, r: $int > $o).
tff(h1, axiom, 0 = $uminus($sum(a, $uminus(a))) | p(a)).
tff(h2, axiom, ~ p(a) | r(a)).
tff(goal, conjecture, r(7)).
P
run ev=2,tha=0
zero='(int_0 = int_neg\(int_0\)|int_neg\(int_0\) = int_0)'
grep -a '^\[TG\] active: ' "$tmp/trace" | grep -aE "$zero" | grep -aFq 'p(a)' || fail 'no true clause was selected'
! grep -aE -A1 "^\[TG\] active: .*$zero" "$tmp/trace" | grep -aq '^\[TN\] new' || fail 'a true clause generated'

cat > "$tmp/input.p" <<'P'
tff(a_type, type, a: $int).
tff(p_type, type, p: $int > $o).
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(h1, axiom, p($sum($sum(a, 1), 1)) | q(a)).
tff(h2, axiom, ! [X: $int] : (~ p(X) | r(X))).
tff(goal, conjecture, r(7)).
P
run ev=2,tha=0
grep -a '^\[T[GN]\]' "$tmp/trace" | awk '
  /^\[TG\] active: / { on = index($0, " p(int_sum("); ev = 0 }
  on && /^\[TN\] new/ {
    if (/\[polynomial_evaluation /) { ev = 1; seen = 1 }
    else if (ev && !/\[demod /) { bad = 1 }
  }
  END { exit !seen || bad }' || fail 'a premise with a simpler form generated'

cat > "$tmp/input.p" <<'P'
tff(f_type, type, f: $i > $int).
tff(g_type, type, g: $i > $i).
tff(a_type, type, a: $i).
tff(b_type, type, b: $i).
tff(p_type, type, p: ($i * $i) > $o).
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(h1, axiom, ! [X: $i, Y: $i] : (~ p(g(g(X)), g(g(Y))) | q($sum(f(X), f(Y))))).
tff(h2, axiom, ! [X: $i, Y: $i] : (~ p(g(g(Y)), g(g(X))) | r($sum(f(X), f(Y))))).
tff(h3, axiom, p(g(g(g(g(g(g(g(g(a)))))))), g(g(b)))).
tff(goal, conjecture, q(1)).
P
run ev=1
made=$(grep -a '^\[TN\] new: .*\[resolve ' "$tmp/trace" | grep -aoE '(q|r)\(int_sum\(f\((b|g)' | head -2 | tr '\n' ' ')
case "$made" in
  'q(int_sum(f(g r(int_sum(f(b ') want='int_sum(f(b)' ;;
  'r(int_sum(f(b q(int_sum(f(g ') want='int_sum(f(g(' ;;
  *) fail "no activation with both conclusions: $made" ;;
esac
grep -a '^\[TG\] active: ' "$tmp/trace" > "$tmp/active"
for p in q r; do
  grep -aFq " $p($want" "$tmp/active" || fail "the sum under $p does not start with $want"
done
echo 'inproc typed follow: ok'
