#!/usr/bin/env bash
# The shallow premise selections still require refutations of the
# original goal. Run the same files through each standalone lane.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cat > "$stage/base.ax" <<'PROBLEM'
fof(irrelevant,axiom,![X] : (color(X) => marked(X))).
fof(rule,axiom,![X] : (p(X) => q(f(X)))).
fof(seed,axiom,p(a)).
PROBLEM
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
fof(goal,conjecture,q(f(a))).
PROBLEM
sed 's/q(f(a))/q(f(b))/' "$stage/input" > "$stage/open"
for lane in focus-neg focus-near focus-age focus-inc focus-queue focus-wide focus-sos \
            focus-arity focus-prune focus-order focus-urr focus-lrs focus-new \
            focus-support focus-active focus-ground;do
  THVM_TPTP_LANE=$lane timeout -k 2 10 "$solver" --proof --wall=3 "$stage/input" > "$stage/proof" 2> "$stage/log"
  grep -q '^% SZS status Theorem ' "$stage/proof"
  grep -Eq "^tptp lane $lane .* r=1$" "$stage/log"
  timeout 14 "$checker" --check --szs "$stage/proof" > "$stage/verdict"
  grep -q '^% SZS status VerifiedGood ' "$stage/verdict"
  THVM_TPTP_LANE=$lane timeout -k 2 10 "$solver" --proof --wall=1 "$stage/open" > "$stage/result" 2> "$stage/log"
  grep -Eq '^% SZS status (Timeout|GaveUp|CounterSatisfiable) ' "$stage/result"
  if grep -q '^% SZS output start Proof ' "$stage/result"; then
    exit 1
  fi
done
echo 'First-order focus lanes and open goals passed'
