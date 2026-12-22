#!/usr/bin/env bash
# split_entry=1: AVATAR splits an input clause on its entry turn, after
# forward simplification by the inputs that entered before it, as Vampire does
# (Saturation/SaturationAlgorithm.cpp, forwardSimplify).  The goal enters
# first, so ~ax cuts `ax | ~t(...)` to a goal unit of age 0 with no guard.
# Without the option the clause is split in two guarded components at once.
#
# Usage: tests/atp/atp_inproc_split_entry.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
base=cfg:select=9,avatar=1,sup=1,goal_tier=-1,sine=-1,age_depth=1,vorder=1,hyp_assume=1,updr_off=1,fsr=1,awr=1:1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$base,$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
  grep '^\[TG\] active:' "$stage/$1.trace" > "$stage/$1.search" || true
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}

cat > "$stage/input" <<'X'
cnf(guard,axiom,(ax | ~t(f(a,b)))).
cnf(step,axiom,(t(f(X,Y)) | ~t(X) | ~t(Y))).
cnf(left,axiom,(t(a) | ~r(Z))).
cnf(right,axiom,(t(b) | ~r(Z))).
cnf(range,axiom,r(c)).
cnf(goal,negated_conjecture,~ax).
X
otter=discount=0,otter_fd=2,otter_fsr=1
run before "$otter"
grep '~t(f(a,b))' "$stage/before.search" | grep -q '<- ('
run after "$otter,split_entry=1"
grep '~t(f(a,b))' "$stage/after.search" > "$stage/unit"
grep -q 'a:0,.*goal:1' "$stage/unit"
if grep -q '<- (' "$stage/unit"; then
  echo 'FAIL: the goal unit still carries a guard'
  exit 1
fi

# Splitting still happens where nothing simplifies the clause, on both loops
# and under both AVATARs, and the last input introduces the shared component.
cat > "$stage/input" <<'X'
cnf(one,axiom,(p(a) | q(b))).
cnf(np,axiom,(~p(a) | s(X))).
cnf(nq,axiom,(~q(b) | s(X))).
cnf(goal,negated_conjecture,~s(c)).
X
for mode in "$otter" "$otter,vavatar=1" discount=1 discount=1,vavatar=1 "$otter,sac=1"; do
  run split "$mode,split_entry=1"
done
sed 's/~s(c))/~u(c))/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check split VerifiedBad
echo 'inputs split on their entry turn after forward simplification'
