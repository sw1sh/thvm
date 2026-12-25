#!/usr/bin/env bash
# Every clausal strategy must retain the original input citations and
# distinguish an unsatisfiable set from a one-symbol change to its goal.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cat > "$stage/base.ax" <<'PROBLEM'
cnf(irrelevant,axiom,(~color(X) | marked(X))).
cnf(rule,axiom,(~p(X) | q(f(X)))).
cnf(seed,axiom,p(a)).
PROBLEM
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
cnf(goal,negated_conjecture,~q(f(a))).
PROBLEM
sed 's/q(f(a))/q(f(b))/' "$stage/input" > "$stage/open"
for lane in cnf-reverse cnf-target cnf-queue cnf-support cnf-unit \
            cnf-positive cnf-age cnf-ground cnf-goal cnf-ext;do
  THVM_TPTP_LANE=$lane timeout -k 2 10 "$solver" --proof --wall=3 "$stage/input" > "$stage/proof" 2> "$stage/log"
  grep -q '^% SZS status Unsatisfiable ' "$stage/proof"
  grep -Eq "^tptp lane $lane .* r=1$" "$stage/log"
  timeout 14 "$checker" --check --szs "$stage/proof" > "$stage/verdict"
  grep -q '^% SZS status VerifiedGood ' "$stage/verdict"
  THVM_TPTP_LANE=$lane timeout -k 2 10 "$solver" --proof --wall=1 "$stage/open" > "$stage/result" 2> "$stage/log"
  grep -Eq '^% SZS status (Timeout|GaveUp|Satisfiable) ' "$stage/result"
  if grep -q '^% SZS output start Proof ' "$stage/result"; then
    exit 1
  fi
done
timeout -k 2 10 "$solver" --proof --wall=3 "$stage/open" > "$stage/result" 2> "$stage/log"
grep -q '^% SZS status Satisfiable ' "$stage/result"
grep -Eq '^% SZS output start (Finite)?Model ' "$stage/result"
grep -Eq '^% SZS output end (Finite)?Model ' "$stage/result"
echo 'Clausal focus lanes, original replay and open goals passed'
