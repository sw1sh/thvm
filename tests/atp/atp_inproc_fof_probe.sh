#!/usr/bin/env bash
# Refute a small clausal goal while the model search is parked, then resume the
# finite-domain climb on a satisfiable input.  The goal is clausal because a
# first-order one goes to the lane under the learned clause priority before the
# model search starts.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cat > "$stage/input" <<'PROBLEM'
cnf(turn,axiom,h(h(X)) = X).
cnf(seed,axiom,(p(h(h(a))) | p(h(h(b))))).
cnf(goal,negated_conjecture,~p(a)).
cnf(goal2,negated_conjecture,~p(b)).
PROBLEM
cat > "$stage/sat.p" <<'PROBLEM'
cnf(yes,axiom,p(a,A,B,C,D,E,F,G,H,I,J,K,L,M,N,O)).
cnf(no,axiom,~p(b,A,B,C,D,E,F,G,H,I,J,K,L,M,N,O)).
PROBLEM
cat > "$stage/tiny.p" <<'PROBLEM'
cnf(fact,axiom,p(a)).
cnf(deny,axiom,~p(b)).
PROBLEM

timeout 20 "$solver" --proof --wall=10 "$stage/input" > "$stage/proof.p" 2> "$stage/log"
grep -q '^% SZS status Unsatisfiable ' "$stage/proof.p"
grep -Eq '^tptp lane fmb-small .* r=0$' "$stage/log"
grep -Eq '^tptp lane vs-ott\+10_1c .* r=1$' "$stage/log"
if grep -q '^tptp lane fmb ' "$stage/log"; then
  exit 1
fi
timeout 15 "$checker" --check --szs "$stage/proof.p" | grep '^% SZS status VerifiedGood '

timeout 20 "$solver" --proof --wall=10 "$stage/sat.p" > "$stage/model" 2> "$stage/log"
grep -q '^% SZS status Satisfiable ' "$stage/model"
grep -q '^% SZS output end FiniteModel ' "$stage/model"
grep -Eq '^tptp lane fmb-small .* r=0$' "$stage/log"
grep -Eq '^tptp lane fmb .* r=1$' "$stage/log"
grep -q '^fmb probe pause ' "$stage/log"
test "$(grep -c '^fmb setup ' "$stage/log")" -eq 1
awk '/^fmb size / { if ($3 != ++n) exit 1 } END { if (n != 2) exit 1 }' "$stage/log"

timeout 20 "$solver" --proof --wall=10 "$stage/tiny.p" "$stage/input" > "$stage/both" 2> "$stage/log"
test "$(awk '/^% SZS status /{print $4}' "$stage/both")" = $'Satisfiable\nUnsatisfiable'
grep -Eq '^tptp lane fmb-small .* r=1$' "$stage/log"
THVM_TPTP_LANE=vamp-lrg timeout 20 "$solver" --proof --wall=10 "$stage/input" > "$stage/repeat" 2> "$stage/log"
grep -q '^% SZS status Unsatisfiable ' "$stage/repeat"
if grep -q '^tptp lane fmb' "$stage/log"; then
  exit 1
fi
echo 'Clausal refutation and finite-domain resume checks passed'
