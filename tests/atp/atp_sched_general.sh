#!/usr/bin/env bash
# The scheduled CLI and the in-process entry use one portfolio on one
# core. A named lane and legacy per-slice diagnostics stay independent.
set -euo pipefail
solver=${1:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
call() {
  timeout -k 2 15 "$solver" --schedule --cores=1 --szs --wall=5 "$@" "$stage/input" > "$stage/out" 2> "$stage/log"
}
prove() {
  local status=$1 block=$2
  call --proof
  test "$(grep -c '^% SZS status ' "$stage/out")" = 1
  grep -q "^% SZS status $status " "$stage/out"
  test "$(grep -c "^% SZS output start $block " "$stage/out")" = 1
  test "$(grep -c "^% SZS output end $block " "$stage/out")" = 1
  grep -Eq '^(tptp (load|THF)|hol:) ' "$stage/log"
  timeout 14 "$solver" --check --szs "$stage/out" > "$stage/verdict"
  grep -q '^% SZS status VerifiedGood ' "$stage/verdict"
  call
  test "$(wc -l < "$stage/out")" = 1
  grep -q "^% SZS status $status " "$stage/out"
}
cat > "$stage/theory.ax" <<'PROBLEM'
thf(p_t,type,p:$i>$o).
thf(a_t,type,a:$i).
thf(b_t,type,b:$i).
thf(pos,axiom,p @ a).
thf(neg,axiom,~ (p @ b)).
PROBLEM
echo "include('theory.ax')." > "$stage/input"
prove Satisfiable FiniteModel
cat >> "$stage/input" <<'PROBLEM'
thf(goal,conjecture,! [F:$i>$o] : ((F @ a) <=> (F @ b))).
PROBLEM
prove CounterSatisfiable FiniteModel
grep -q 'schedule winner: thf-model' "$stage/log"
cat > "$stage/input" <<'PROBLEM'
thf(i_t,type,i:$i>$i).
thf(i_d,definition,i = (^ [X:$i] : X)).
thf(goal,conjecture,? [F:$i>$i] : ! [Y:$i] : ((F @ Y) = Y)).
PROBLEM
prove Theorem Proof
grep -Eq 'schedule winner: (thf-witness|hol-)' "$stage/log"
cat > "$stage/base.ax" <<'PROBLEM'
fof(rule,axiom,![X] : (p(X) => q(f(X)))).
fof(seed,axiom,p(a)).
PROBLEM
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
fof(goal,conjecture,q(f(a))).
PROBLEM
prove Theorem Proof
cat > "$stage/input" <<'PROBLEM'
cnf(rule,axiom,(~p(X) | q(f(X)))).
cnf(seed,axiom,p(a)).
cnf(neg,negated_conjecture,~q(f(a))).
PROBLEM
prove Unsatisfiable Proof
timeout -k 2 15 "$solver" --lane=sup --szs --wall=5 "$stage/input" > "$stage/out" 2> "$stage/log"
grep -q '^% SZS status Unsatisfiable ' "$stage/out"
if grep -Eq '^tptp (load|THF) ' "$stage/log";then exit 1;fi
mkdir "$stage/errors"
THVM_ATP_SCHED_ERRDIR="$stage/errors" call
grep -q '^% SZS status Unsatisfiable ' "$stage/out"
if grep -Eq '^tptp (load|THF) ' "$stage/log";then exit 1;fi
test -n "$(ls -A "$stage/errors")"
echo 'Single-core clausal, first-order and higher-order schedule passed'
