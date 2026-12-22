#!/usr/bin/env bash
# A lane that gives up returns the symbols it introduced. A numeral it
# computed must go with its label, or the next lane's first new numeral
# shares that label and two integers become equal. numeral_parity.p is
# false: q holds of odd numbers and r of even ones.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
data=$root/tests/atp/data/tfa/numeral_parity.p
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_PROOFCHECK_STRICT=1

for workers in 1 4; do
  THVM_ATP_SCHED_MAX_PAR=$workers timeout 12 "$solver" --proof --wall=6 "$data" \
    > "$stage/out" 2> "$stage/log" || true
  if grep -Eq '^% SZS status (Theorem|Unsatisfiable|ContradictoryAxioms) ' "$stage/out"; then
    echo "a false conjecture was proved with $workers worker(s)" >&2
    exit 1
  fi
  # Several lanes computed numerals, so a stale label had its chance.
  test "$(grep -cE '^tptp lane .* steps [1-9][0-9]* r=0$' "$stage/log")" -ge 3
done

# What the chains do reach is proved by the first lane to refute it, and each
# evaluation in the proof holds.
sed 's/^tff(meet, .*/tff(both, conjecture, (q(41) \& r(40)))./' "$data" > "$stage/input"
timeout 12 "$solver" --proof --wall=6 "$stage/input" > "$stage/proof" 2> "$stage/log"
grep -q '^% SZS status Theorem ' "$stage/proof"
test "$(grep -cE '^tptp lane .* r=1$' "$stage/log")" = 1
(cd "$stage" && THVM_PROOFCHECK_DBG=1 timeout 15 "$checker" --check --szs proof) > "$stage/check" 2>&1 || true
grep -q 'rule=evaluation verdict=VALID' "$stage/check"
if grep 'rule=evaluation verdict=' "$stage/check" | grep -v 'verdict=VALID'; then exit 1; fi
echo 'Numeral label checks passed'
