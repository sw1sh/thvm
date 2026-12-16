#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_ATP_SCHED_MAX_PAR=1
cat > "$stage/input" <<'INPUT'
cnf(fact,axiom,(~p(X) | q(X))).
cnf(given,hypothesis,p(a)).
cnf(goal,negated_conjecture,~q(a)).
INPUT
cfg=cfg:avatar=0,discount=0,select=17,fsr=0,bs_off=1,sup=1,unfold_defs=0,der=0,updr_off=1,goal_tier=-1,awr=1:1

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
}
# A hypothesis is a goal clause by default, an assumption on request.
run goal ''
grep -F 'active:' "$stage/goal.trace" | grep -F ' p(a)' | grep -Fq 'goal:1}'
run assumption ',hyp_assume=1'
grep -F 'active:' "$stage/assumption.trace" | grep -F ' p(a)' | grep -Fq 'goal:2}'
grep -F 'active:' "$stage/assumption.trace" | grep -F '~q(a)' | grep -Fq 'goal:1}'
THVM_TPTP_LANE="$cfg,hyp_assume=2" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/error.out" 2>&1 || true
grep -q '^% SZS status Error ' "$stage/error.out"
echo 'Hypothesis records as assumptions per lane passed'
