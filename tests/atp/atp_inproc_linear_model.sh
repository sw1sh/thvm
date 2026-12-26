#!/usr/bin/env bash
# linear-model finds models that no finite domain has, on lines of naturals,
# integers and rationals with points beside them, and claims nothing where
# one more axiom rules every model out.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1
run() {
  THVM_TPTP_LANE=linear-model timeout 10 "$solver" --proof --wall=4 "$tmp/$1.p" > "$tmp/$1.out" 2> "$tmp/$1.trace" || true
}
# model NAME POINTS LINE: the clauses on stdin have a model of that kind.
model() {
  cat > "$tmp/$1.p"
  run "$1"
  grep -q '^% SZS status Satisfiable ' "$tmp/$1.out" || { echo "$1: no model" >&2; exit 1; }
  grep -Eq "^linear model $2 points . lines $3: 1," "$tmp/$1.trace" || { echo "$1: another model" >&2; exit 1; }
  grep -q '^% SZS output start Model' "$tmp/$1.out"
}
# none NAME FORMULA: with the formula the problem has no model.
none() {
  { cat "$tmp/$1.p"; echo "$2"; } > "$tmp/$1.none.p"
  run "$1.none"
  if grep -q '^% SZS status \(Satisfiable\|CounterSatisfiable\) ' "$tmp/$1.none.out"; then
    echo "$1: a model of a contradiction" >&2
    exit 1
  fi
}

# A strict order in which everything has something above it.
model serial 0 N <<'P'
fof(irreflexive, axiom, ! [X] : ~ less(X,X)).
fof(transitive, axiom, ! [X,Y,Z] : ((less(X,Y) & less(Y,Z)) => less(X,Z))).
fof(serial, axiom, ! [X] : ? [Y] : less(X,Y)).
P
none serial 'fof(last, axiom, ? [Y] : ! [X] : ~ less(Y,X)).'

# Something below everything as well, one after the other.
model both 0 Z <<'P'
fof(irreflexive, axiom, ! [X] : ~ less(X,X)).
fof(transitive, axiom, ! [X,Y,Z] : ((less(X,Y) & less(Y,Z)) => less(X,Z))).
fof(above, axiom, ! [X] : (less(X,s(X)) & ! [Y] : ~ (less(X,Y) & less(Y,s(X))))).
fof(below, axiom, ! [X] : s(p(X)) = X).
P
none both 'fof(first, axiom, ? [X] : ! [Y] : (less(X,Y) | X = Y)).'

# A dense order without ends.
model dense 0 Q <<'P'
fof(irreflexive, axiom, ! [X] : ~ less(X,X)).
fof(transitive, axiom, ! [X,Y,Z] : ((less(X,Y) & less(Y,Z)) => less(X,Z))).
fof(total, axiom, ! [X,Y] : (less(X,Y) | X = Y | less(Y,X))).
fof(above, axiom, ! [X] : ? [Y] : less(X,Y)).
fof(below, axiom, ! [X] : ? [Y] : less(Y,X)).
fof(dense, axiom, ! [X,Y] : (less(X,Y) => ? [Z] : (less(X,Z) & less(Z,Y)))).
P
none dense 'fof(gap, axiom, ? [X,Y] : (less(X,Y) & ! [Z] : (~ less(X,Z) | ~ less(Z,Y)))).'

# An injection that misses one thing, and a point above all the others.
model top 1 N <<'P'
fof(injective, axiom, ! [X,Y] : (s(X) = s(Y) => X = Y)).
fof(zero, axiom, ! [X] : s(X) != zero).
fof(fixed, axiom, s(top) = top).
fof(above, axiom, ! [X] : (X = top | less(X,top))).
fof(step, axiom, ! [X] : (X = top | (less(X,s(X)) & ~ less(s(X),X)))).
fof(irreflexive, axiom, ! [X] : ~ less(X,X)).
fof(transitive, axiom, ! [X,Y,Z] : ((less(X,Y) & less(Y,Z)) => less(X,Z))).
P
none top 'fof(onto, axiom, ! [Y] : ? [X] : s(X) = Y).'

# With a conjecture the model refutes it.
{ cat "$tmp/serial.p"; echo 'fof(goal, conjecture, ? [X,Y] : (less(X,Y) & less(Y,X))).'; } > "$tmp/refuted.p"
run refuted
grep -q '^% SZS status CounterSatisfiable ' "$tmp/refuted.out"

# Reading a model into Wolfram Language makes its variables symbols. None may be named as one of
# its own: I, E, N, C, D, K or O.
if grep -E '[^A-Za-z0-9_][IENCDKO][^A-Za-z0-9_]' "$tmp"/*.out | grep '^[^:]*:tff('; then exit 1; fi
echo 'models on number lines: ok'
