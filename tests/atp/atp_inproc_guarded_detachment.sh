#!/usr/bin/env bash
# Resolve guards before applying detachment. Keep original row numbers.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12 THVM_PROOFCHECK_STRICT=1

cat > "$tmp/problem" <<'END'
cnf(other,axiom,(unrelated(X,Y) | aux(X))).
cnf(use_rules,axiom,rules).
cnf(use_first,axiom,first).
cnf(use_second,axiom,~disabled).
cnf(detach,axiom,(~rules | ~holds(link(X,Y)) | ~holds(X) | holds(Y))).
cnf(fact,axiom,holds(a)).
cnf(arrow,axiom,(~first | holds(link(a,link(m(X),n(X)))) | disabled)).
cnf(other_rule,axiom,(~missing | holds(link(m(X),n(X))))).
cnf(minor,axiom,holds(m(c))).
cnf(target,axiom,(~holds(n(c)) | hidden)).
cnf(conjecture,negated_conjecture,~hidden).
END
cat > "$tmp/fof" <<'END'
fof(schema,axiom, (rules <=> ! [X,Y] : ((holds(X) & holds(imp(X,Y))) => holds(Y)))).
fof(enable,axiom, rules).
fof(unused,axiom, (dormant => ! [Z] : holds(Z))).
fof(basic,axiom, holds(a)).
fof(step,axiom, (first <=> ! [X] : holds(imp(a,imp(m(X),n(X)))))).
fof(use_first,axiom, first).
fof(last,axiom, holds(m(c))).
fof(result,axiom, (finished <=> holds(n(c)))).
fof(task,conjecture, finished).
END
cat > "$tmp/laws" <<'END'
cnf(use,axiom,enable).
cnf(irrelevant,axiom,(other(X,Y) | ~none(Y))).
cnf(axiom1,axiom,(~enable | valid(imp(j(X,X),X)))).
cnf(axiom2,axiom,valid(imp(X,j(Y,X)))).
cnf(axiom3,axiom,(~enable | valid(imp(j(X,Y),j(Y,X))))).
cnf(axiom4,axiom,valid(imp(imp(X,Y),imp(j(Z,X),j(Z,Y))))).
cnf(detach,axiom,(valid(Y) | ~valid(X) | ~valid(imp(X,Y)) | ~enable)).
cnf(arrow,axiom,(~enable | imp(X,Y)=j(n(X),Y))).
cnf(goal,negated_conjecture,~valid(imp(a,a))).
END
prove() {
  timeout -k 2 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q "^% SZS status $1 " "$tmp/out"
  grep -Eq '^tptp lane horn-detachment .* r=1$' "$tmp/log"
  grep -q 'inference(resolution,' "$tmp/out"
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 16 "$checker" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check" || { tail -7 "$tmp/check"; exit 1; }
  done
}
reject() {
  timeout -k 2 12 "$solver" --proof --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Satisfiable ' "$tmp/out"
  if grep -q '^% SZS output start Proof ' "$tmp/out"; then exit 1; fi
}
for mode in 0 1; do
  export THVM_ATP_PROOF_SHORTEN="$mode"
  cp "$tmp/problem" "$tmp/input"
  prove Unsatisfiable
  grep -q 'use_second' "$tmp/out"
  if grep -q 'other_rule' "$tmp/out"; then exit 1; fi
  sed '/^cnf(use_second,/d' "$tmp/problem" > "$tmp/input"
  timeout 16 "$checker" --check --szs "$tmp/out" > "$tmp/check"
  if grep -q '^% SZS status VerifiedGood ' "$tmp/check"; then exit 1; fi
  cp "$tmp/laws" "$tmp/input"
  prove Unsatisfiable
  grep -q 'inference(rw,' "$tmp/out"
  cp "$tmp/fof" "$tmp/input"
  prove Theorem
done
sed 's/use_second,axiom,~disabled/use_second,axiom,disabled/' "$tmp/problem" > "$tmp/input"
reject
sed '/^cnf(use_rules,/d' "$tmp/problem" > "$tmp/input"
reject
sed '/^cnf(use_first,/d' "$tmp/problem" > "$tmp/input"
reject
# Implication may already be expanded in the input language.
cat > "$tmp/input" <<'END'
cnf(rule,axiom,(~holds(X) | holds(Y) | ~holds(v(n(X),Y)))).
cnf(contract,axiom,holds(v(n(v(X,X)),X))).
cnf(insert,axiom,holds(v(n(X),v(Y,X)))).
cnf(swap,axiom,holds(v(n(v(X,Y)),v(Y,X)))).
cnf(lift,axiom,holds(v(n(v(n(X),Y)),v(n(v(Z,X)),v(Z,Y))))).
cnf(goal,negated_conjecture,~holds(v(n(v(a,v(b,c))),v(v(a,b),c)))).
END
prove Unsatisfiable
sed 's/~holds(v(n(X),Y))/~holds(v(j(X),Y))/' "$tmp/input" > "$tmp/mutated"
mv "$tmp/mutated" "$tmp/input"
timeout -k 2 14 "$solver" --proof --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
if grep -Eq '^tptp lane horn-detachment .* r=1$' "$tmp/log"; then exit 1; fi
grep -Eq '^% SZS status (Satisfiable|Timeout|GaveUp) ' "$tmp/out"
echo 'Guarded detachment with positive and negative premises passed'
