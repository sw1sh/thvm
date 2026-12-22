#!/usr/bin/env bash
# The lanes of `vstrat.py follow` clausify formulas in Vampire 5.1.2's order.
#
# data/inproc/vampire_formula_clauses.txt holds small formula sets, each with
# a strategy, the lane it maps to and the clauses Vampire started from.  The
# order of the clauses, of their literals and of an equation's sides counts.
# A refuted set's proof must also replay strictly.
#
# Usage: tests/atp/atp_inproc_vampire_formulas.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
export solver=${1:-$root/bin/tptp_inproc} checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export LC_ALL=C THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_FOL_TRACE_GIVEN=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400

canon() {
  awk 'function number(s, pat, letter, seen, count,   r, w) {
    r = ""
    while (match(s, pat)) {
      w = substr(s, RSTART, RLENGTH)
      if (!(w in seen)) {
        seen[w] = letter count[letter == "X"]++
      }
      r = r substr(s, 1, RSTART - 1) seen[w]
      s = substr(s, RSTART + RLENGTH)
    }
    return r s
  }
  /^\[TP\] final: / {
    sub(/^\[TP\] final: [0-9]+\. /, "")
    sub(/ *\{.*/, "")
    gsub(/ /, "")
    split("", var)
    n[1] = 0
    print number(number(number($0, "X[0-9]+", "X", var, n), "sk[0-9]+", "S", made, n), "def[0-9]+", "N", made, n)
  }'
}

run() {
  cd "$1"
  local name
  name=$(sed -n 's/^% case //p' case)
  grep '^fof(' case > input
  sed -n 's/^= //p' case > want
  THVM_TPTP_LANE=$(sed -n 's/^% lane //p' case) timeout 9 "$solver" --proof --wall=4 input > out 2> trace || true
  canon < trace > got
  if ! cmp -s want got; then
    echo "FAIL $name $(sed -n 's/^% strategy //p' case)"
    diff want got | head -5
    return
  fi
  if grep -Eq '^% SZS status (Unsatisfiable|Theorem) ' out; then
    sed -n '/^% SZS output start/,/^% SZS output end/p' out > proof
    timeout 14 "$checker" --check --szs proof > check 2>&1 || true
    if ! grep -q '^% SZS status VerifiedGood ' check; then
      echo "FAIL $name: proof not verified"
      return
    fi
    echo refuted
    return
  fi
  echo same
}
export -f canon run

awk -v dir="$stage" '/^% case / {
    n++
    path = sprintf("%s/%03d", dir, n)
    system("mkdir -p " path)
  }
  n { print > (path "/case") }' "$root/tests/atp/data/inproc/vampire_formula_clauses.txt"

find "$stage" -mindepth 1 -maxdepth 1 -type d | sort | xargs -P 4 -I{} bash -c 'run "$1"' _ {} > "$stage/results"
if grep -q FAIL "$stage/results"; then
  grep -v '^same$\|^refuted$' "$stage/results"
  exit 1
fi
total=$(wc -l < "$stage/results")
refuted=$(grep -c '^refuted$' "$stage/results" || true)
test "$total" -eq 20 && test "$refuted" -gt 0
echo "Vampire's formula clauses: $((total)) sets in order, $refuted refuted and replayed"
