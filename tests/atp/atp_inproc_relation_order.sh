#!/usr/bin/env bash
# A relation proof must cite the given equations, including the
# derivations of any Boolean or converse laws that it reuses.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

cat > "$tmp/basis" <<'END'
cnf(union,axiom,j(X,Y)=j(Y,X)).
cnf(assoc,axiom,j(X,j(Y,Z))=j(j(X,Y),Z)).
cnf(partition,axiom,X=j(n(j(n(X),n(Y))),n(j(n(X),Y)))).
cnf(intersect,axiom,m(X,Y)=n(j(n(X),n(Y)))).
cnf(compose,axiom,p(X,p(Y,Z))=p(p(X,Y),Z)).
cnf(unit,axiom,p(X,e)=X).
cnf(dist,axiom,p(j(X,Y),Z)=j(p(X,Z),p(Y,Z))).
cnf(reverse,axiom,t(t(X))=X).
cnf(add,axiom,t(j(X,Y))=j(t(X),t(Y))).
cnf(mul,axiom,t(p(X,Y))=p(t(Y),t(X))).
cnf(cycle,axiom,j(p(t(X),n(p(X,Y))),n(Y))=n(Y)).
cnf(all,axiom,u=j(X,n(X))).
cnf(empty,axiom,o=m(X,n(X))).
END

prove_relation() {
  timeout 18 "$solver" --proof --wall=5 --ueq-lane=relation-order "$tmp/input" > "$tmp/proof" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
  grep -Eq '^tptp lane relation-order .* r=1' "$tmp/log"
  test "$(grep -c '^% SZS output start ' "$tmp/proof")" -eq 1
  test "$(grep -c '^% SZS output end ' "$tmp/proof")" -eq 1
  grep -q 'inference(rw,' "$tmp/proof"
  timeout 18 "$cli" --check --szs "$tmp/proof" > "$tmp/replay" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
  bash "$here/check_order_trace.sh" "$tmp/proof"
}

reject_relation() {
  timeout 18 "$solver" --proof --wall=5 --ueq-lane=relation-order "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
  grep -q '^% SZS status GaveUp ' "$tmp/out"
  ! grep -q 'SZS output start' "$tmp/out"
}

goal() {
  cat "$tmp/basis" > "$tmp/input"
  printf 'cnf(goal,negated_conjecture,%s).\n' "$1" >> "$tmp/input"
}

for eq in 't(e)!=e' 'p(e,a)!=a' 'j(n(b),n(b))!=n(b)' 'o!=n(u)' \
          'j(p(a,b),o)!=p(a,b)' 'j(a,a)!=a' 'n(n(c))!=c' 'j(x,u)!=u'; do
  goal "$eq"
  prove_relation
done
for eq in 'p(a,b)!=p(b,a)' 'j(a,b)!=a' 'n(a)!=a' 'o!=u' 't(a)!=a'; do
  goal "$eq"
  reject_relation
done
goal 'n(n(c))!=c'
sed '/^cnf(partition,/d' "$tmp/input" > "$tmp/bad"
cp "$tmp/bad" "$tmp/input"
reject_relation
echo 'Derived unit and Boolean laws passed'

# Use the unit law in reverse and exchange the arguments of a sum.
goal 'j(o,a)!=a'
sed -e 's/p(X,e)=X/X=p(X,e)/' -e 's/j(X,Y)=j(Y,X)/j(Y,X)=j(X,Y)/' "$tmp/input" > "$tmp/reversed"
cp "$tmp/reversed" "$tmp/input"
prove_relation
goal 'p(a,j(b,c))!=j(p(a,b),p(a,c))'
prove_relation
sed '/^cnf(mul,/d' "$tmp/input" > "$tmp/bad"
cp "$tmp/bad" "$tmp/input"
reject_relation
goal 'p(a,j(b,c))!=j(p(b,a),p(c,a))'
reject_relation
echo 'Reversed input and both sides of distribution passed'

for eq in 'j(a,m(a,b))!=a' 'm(j(a,b),a)!=a' 'm(a,m(b,c))!=m(m(b,a),c)' \
          'n(j(a,b))!=m(n(a),n(b))' 'n(m(a,b))!=j(n(a),n(b))' \
          'm(j(a,b),j(a,b))!=j(a,b)' 'm(a,u)!=a' 'm(a,o)!=o'; do
  goal "$eq"
  prove_relation
done
goal 'n(j(a,b))!=j(n(a),n(b))'
reject_relation
goal 'm(a,m(a,b))!=a'
reject_relation
echo 'Derived lattice laws and duality passed'

# Order preservation and reversal need different argument directions.
for eq in 't(n(a))!=n(t(a))' 't(m(a,b))!=m(t(a),t(b))' 't(u)!=u' 't(o)!=o'; do
  goal "$eq"
  prove_relation
done
for eq in 'j(t(a),t(b))!=t(b)' 'j(n(b),n(a))!=n(a)' \
          'j(p(a,c),p(b,c))!=p(b,c)' 'j(p(c,a),p(c,b))!=p(c,b)' \
          'j(p(a,m(a,c)),p(b,c))!=p(b,c)'; do
  goal "$eq"
  echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
  prove_relation
done
for eq in 'j(n(a),n(b))!=n(b)' 'j(t(b),t(a))!=t(a)' 'j(p(a,c),p(c,b))!=p(c,b)'; do
  goal "$eq"
  echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
  reject_relation
done
goal 'j(t(a),t(b))!=t(b)'
echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
sed -e 's/t(t(X))=X/X=t(t(X))/' -e 's/t(j(X,Y))=j(t(X),t(Y))/j(t(X),t(Y))=t(j(X,Y))/' \
    -e 's/u=j(X,n(X))/j(X,n(X))=u/' -e 's/o=m(X,n(X))/m(X,n(X))=o/' "$tmp/input" > "$tmp/reversed"
cp "$tmp/reversed" "$tmp/input"
prove_relation
echo 'Order of complement, converse and composition passed'

# Both residuation laws must come from the same cycle axiom.
for eq in 'j(p(n(p(a,b)),t(b)),n(a))!=n(a)' 'p(a,o)!=o' 'p(o,b)!=o' \
          'p(n(p(a,u)),u)!=n(p(a,u))'; do
  goal "$eq"
  prove_relation
done
goal 'm(b,p(t(a),c))!=o'
echo 'cnf(disjoint,axiom,m(p(a,b),c)=o).' >> "$tmp/input"
prove_relation
goal 'm(p(a,b),c)!=o'
echo 'cnf(disjoint,axiom,o=m(p(t(a),c),b)).' >> "$tmp/input"
prove_relation
goal 'j(p(n(c),b),n(a))!=n(a)'
echo 'cnf(h,axiom,j(p(a,t(b)),c)=c).' >> "$tmp/input"
prove_relation
goal 'j(p(c,t(b)),a)!=a'
echo 'cnf(h,axiom,j(p(n(a),b),n(c))=n(c)).' >> "$tmp/input"
prove_relation
for eq in 'm(b,p(a,c))!=o' 'm(p(c,t(b)),b)!=o'; do
  goal "$eq"
  echo 'cnf(disjoint,axiom,m(p(a,b),c)=o).' >> "$tmp/input"
  reject_relation
done
goal 'p(a,o)!=o'
sed '/^cnf(cycle,/d' "$tmp/input" > "$tmp/bad"
cp "$tmp/bad" "$tmp/input"
reject_relation
echo 'Both cycle laws and disjoint compositions passed'

# Modular and Dedekind inequalities. The missing converse is significant.
for eq in 'j(m(j(a,b),n(b)),a)!=a' \
          'j(m(p(a,b),c),p(a,m(b,p(t(a),c))))!=p(a,m(b,p(t(a),c)))' \
          'j(m(p(a,b),c),p(m(a,p(c,t(b))),b))!=p(m(a,p(c,t(b))),b)' \
          'j(m(c,p(a,b)),p(m(a,p(c,t(b))),m(b,p(t(a),c))))!=p(m(a,p(c,t(b))),m(b,p(t(a),c)))' \
          'j(a,p(p(a,t(a)),a))!=p(p(a,t(a)),a)'; do
  goal "$eq"
  prove_relation
done
for eq in 'j(m(j(a,b),b),a)!=a' \
          'j(m(p(a,b),c),p(a,m(b,p(a,c))))!=p(a,m(b,p(a,c)))' \
          'j(m(p(a,b),c),p(m(a,p(t(b),c)),b))!=p(m(a,p(t(b),c)),b)' \
          'j(a,p(p(a,a),a))!=p(p(a,a),a)'; do
  goal "$eq"
  reject_relation
done
echo 'Modular laws and Dedekind inequality passed'

# Functionality preserves intersections and disjointness.
for eq in 'p(a,m(b,c))!=m(p(a,b),p(a,c))' 'm(p(a,b),p(a,n(b)))!=o' \
          'j(p(t(p(a,b)),p(a,b)),e)!=e'; do
  goal "$eq"
  echo 'cnf(h,axiom,j(p(t(a),a),e)=e).' >> "$tmp/input"
  echo 'cnf(k,axiom,j(p(t(b),b),e)=e).' >> "$tmp/input"
  prove_relation
done
goal 'j(p(t(a),a),e)!=e'
echo 'cnf(h,axiom,m(p(a,X),p(a,n(X)))=o).' >> "$tmp/input"
prove_relation
for h in 'm(p(a,b),p(a,n(b)))=o' \
         'm(p(a,X),p(b,n(X)))=o'; do
  goal 'j(p(t(a),a),e)!=e'
  echo "cnf(h,axiom,$h)." >> "$tmp/input"
  reject_relation
done
goal 'm(p(a,b),p(a,c))!=p(a,m(b,c))'
echo 'cnf(h,axiom,j(p(a,t(a)),e)=e).' >> "$tmp/input"
reject_relation
echo 'Functional composition and universal disjointness passed'

# Composition by a subidentity and restriction to a domain.
goal 'm(a,b)!=p(m(a,e),b)'
echo 'cnf(v,axiom,p(a,u)=a).' >> "$tmp/input"
prove_relation
for eq in 'p(a,b)!=m(p(a,u),b)' 'm(n(p(a,u)),e)!=m(e,n(a))'; do
  goal "$eq"
  echo 'cnf(r,axiom,j(a,e)=e).' >> "$tmp/input"
  prove_relation
done
for eq in 'm(a,b)!=p(a,b)' 'm(p(a,c),p(b,c))!=p(m(a,b),c)'; do
  goal "$eq"
  echo 'cnf(r,axiom,j(a,e)=e).' >> "$tmp/input"
  echo 'cnf(s,axiom,j(e,b)=e).' >> "$tmp/input"
  prove_relation
  goal "$eq"
  echo 'cnf(s,axiom,j(e,b)=e).' >> "$tmp/input"
  reject_relation
done
goal 'm(a,b)!=p(m(a,e),b)'
reject_relation
goal 'p(a,b)!=m(p(a,u),b)'
echo 'cnf(r,axiom,j(a,e)=a).' >> "$tmp/input"
reject_relation
echo 'Subidentity and domain restrictions passed'

# A relation closed under composition with the universal relation
# can restrict either side of the intermediate component.
for eq in 'p(m(a,t(v)),m(v,b))!=p(a,m(v,b))' \
          'p(m(a,t(v)),m(v,b))!=p(m(a,t(v)),b)'; do
  goal "$eq"
  echo 'cnf(v,axiom,p(v,u)=v).' >> "$tmp/input"
  prove_relation
  goal "$eq"
  reject_relation
done
goal 'j(n(p(a,b)),p(a,c))!=j(p(a,c),n(p(a,m(b,n(c)))))'
prove_relation
goal 'j(n(p(a,b)),p(a,c))!=j(p(a,c),n(p(a,m(b,c))))'
reject_relation
echo 'Intermediate restrictions and complemented sums passed'

# Uninterpreted contexts preserve equality but need not be injective.
goal 'pair(j(a,b),j(b,a))!=pair(b,a)'
echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
reject_relation
goal 'pair(j(a,b),m(b,a))!=pair(b,a)'
echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
prove_relation
goal 'box(f(m(b,a),n(n(c))))!=box(f(a,c))'
echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
prove_relation
goal 'wrap(a)!=wrap(b)'
echo 'cnf(h,axiom,j(a,b)=b).' >> "$tmp/input"
reject_relation
goal 'f(a,a)!=g(a,a)'
reject_relation
goal 'a!=b'
echo 'cnf(h,axiom,f(a,c)=f(b,c)).' >> "$tmp/input"
reject_relation
echo 'Uninterpreted congruence passed'
