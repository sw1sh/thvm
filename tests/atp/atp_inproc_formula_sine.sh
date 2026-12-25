#!/usr/bin/env bash
# vpp.ss selects whole input formulas before clausification, as Vampire does
# (Shell/Preprocess.cpp, Shell/SineUtils.cpp).  Read off the clauses instead,
# a Skolem symbol would be the least general symbol of the clauses that hold
# it, so no goal could reach them, and a formula of several clauses would
# count its symbols several times against the generality threshold.
#
# Usage: tests/atp/atp_inproc_formula_sine.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=400 THVM_ATP_RSS_ABORT_MB=1400
base=cfg:select=9,avatar=0,sup=1,discount=1,goal_tier=-1,sine=-1,age_depth=1,vorder=1,hyp_assume=1,updr_off=1,fsr=1,awr=1:1

run() {
  THVM_TPTP_LANE="$base,$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep '^\[TP\] final:' "$stage/$1.trace" > "$stage/$1.final" || true
}
proved() {
  grep -q "^% SZS status Theorem " "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status VerifiedGood for $1.proof" "$stage/$1.check"
}

# The premise gives an s below every r; its Skolem function occurs nowhere
# else.  The other premises are out of the goal's reach.
cat > "$stage/input" <<'X'
fof(below,axiom,![X] : (r(X) => ?[Y] : (s(X,Y) & t(Y)))).
fof(use,axiom,![X,Y] : ((s(X,Y) & t(Y)) => q(X))).
fof(start,axiom,r(a)).
fof(far,axiom,![X] : (u(X) => w(X))).
fof(away,axiom,u(b)).
fof(goal,conjecture,q(a)).
X
run skolem vpp.ss=1
proved skolem
if grep -Eq 'u\(|w\(' "$stage/skolem.final"; then
  echo 'FAIL: a premise out of reach was selected'
  exit 1
fi

# p occurs in two formulas but in five clauses: a threshold of 2 admits it.
cat > "$stage/input" <<'X'
fof(def,axiom,![X] : (p(X) <=> (m(X) & n(X) & o(X)))).
fof(parts,axiom,(m(a) & n(a) & o(a))).
fof(goal,conjecture,p(a)).
X
run several vpp.ss=1,vpp.sgt=2
proved several

# $false names no symbol: the only formula that holds it has p as its least
# general one, and p reaches it.
cat > "$stage/input" <<'X'
fof(never,axiom,![X] : ((p(X) & m(X)) => $false)).
fof(all,axiom,![X] : (m(X) | n(X))).
fof(some,axiom,![X] : (m(X) | o(X))).
fof(given,axiom,m(a)).
fof(goal,conjecture,~p(a)).
X
run falsum vpp.ss=1
proved falsum

# Clause input keeps its own numbers and its own selection.
cat > "$stage/input" <<'X'
cnf(one,axiom,(~r(X) | q(X))).
cnf(two,axiom,r(a)).
cnf(far,axiom,u(b)).
cnf(goal,negated_conjecture,~q(a)).
X
run clauses vpp.ss=1
grep -q '^% SZS status Unsatisfiable ' "$stage/clauses.out"
test "$(grep -c . "$stage/clauses.final")" = 3
grep -q 'final: 4\. ~q(a)' "$stage/clauses.final"
echo 'premises are selected as formulas, in selection order, and the proofs replay'
