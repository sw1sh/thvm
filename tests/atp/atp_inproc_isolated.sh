#!/usr/bin/env bash
# A positive equality with an unconstrained side can be eliminated
# against a pair of different objects. Dependent variables stay rigid.
set -euo pipefail
solver=$(cd "$(dirname "${1:-bin/tptp_inproc}")" && pwd)/$(basename "${1:-bin/tptp_inproc}")
checker=$(cd "$(dirname "${2:-bin/FindProof}")" && pwd)/$(basename "${2:-bin/FindProof}")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
cat > core <<'EOF'
cnf(first,axiom,(Z=u(X,Y) | p(X,c))).
cnf(second,axiom,(p(w(X,Z),X) | u(X,Y)=Z)).
cnf(deny,axiom,(~p(X,c) | ~p(X,d) | ~p(Y,X))).
EOF
solve() {
  timeout 12 "$solver" --proof --wall=3 input > proof.p 2> trace
}
positive() {
  solve
  grep -q "^% SZS status ${1:-Unsatisfiable} " proof.p
  grep -Eq '^tptp lane isolated .* r=1$' trace
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$checker" --check --szs proof.p > check 2>&1
    grep -q '^% SZS status VerifiedGood ' check || { tail -30 check >&2; cat proof.p >&2; exit 1; }
  done
}
negative() {
  solve
  grep -Eq '^% SZS status (Satisfiable|Timeout|GaveUp) ' proof.p
  if grep -Eq '^tptp lane isolated .* r=1$' trace; then exit 1; fi
}
echo 'cnf(diff,axiom,a!=b).' > diff
cat diff core > input
positive
grep -q 'superposition' proof.p
echo 'fof(pair,axiom,q("red","green")).' > pair
cat core pair > input
positive
grep -Fq 'introduced(theory,[distinctness_axiom],[])' proof.p
grep -q '"red"' proof.p
if grep -q 'dob[0-9]' proof.p; then exit 1; fi
cp core input
negative
echo 'fof(only,axiom,q("one","one")).' >> input
negative
cat core > input
echo "fof(quoted,axiom,q('\"one\"','\"two\"'))." >> input
negative
cat diff core | sed 's/p(X,c)))/p(Z,c)))/' > input
negative
cat diff core | sed 's/Z=u(X,Y)/Z=u(X,Z)/' > input
negative
cat diff core | sed 's/p(Y,X)/p(X,X)/' > input
negative
cat diff core | sed 's/p(Y,X)/p(Y,X) | ~r(Y)/' > input
negative
echo 'fof(th,conjecture,"a"!="b").' > input
positive Theorem
for formula in '""="two"' '"a\"b"="a\\b"' '"dob0"="dob1"'; do
  echo "fof(eq,axiom,$formula)." > input
  positive
done
for formula in '![X,Y]:X=Y' '![X]:X=h(a)'; do
  echo "fof(all,axiom,$formula)." > input
  echo 'fof(objects,axiom,q("one","two")).' >> input
  positive
done
echo 'fof(all,axiom,![X,Y]:X=Y).' > input
echo 'fof(one,axiom,q("one",dob1)).' >> input
negative
echo 'fof(refl,axiom,"a"="a").' > input
negative
echo 'Isolated-variable resolution and replay checks passed'
