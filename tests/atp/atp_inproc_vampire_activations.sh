#!/usr/bin/env bash
# The lanes of `vstrat.py follow` activate clauses in Vampire 5.1.2's order.
#
# data/inproc/vampire_activations.txt holds small clause sets, each with a
# strategy, the lane it maps to and the clauses Vampire activated under that
# strategy (--show_active on, shuffling off), all of them or, after "% first",
# the first so many.  A stored clause has its variables erased, its equations'
# sides and its literals sorted and its AVATAR assumptions dropped, so the
# comparison is on the clauses' order; $less and the numbers of a typed set
# have our names.  A set Vampire refutes ("% refuted") must be refuted, by a
# proof that replays strictly.
#
# Usage: tests/atp/atp_inproc_vampire_activations.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
export solver=${1:-$root/bin/tptp_inproc} checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export LC_ALL=C THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_FOL_TRACE_GIVEN=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400

canon() {
  awk '/^\[TG\] active: / {
    sub(/^\[TG\] active: [0-9]+\. /, "")
    sub(/ *\{.*/, "")
    sub(/ *\[.*/, "")
    sub(/ *<- \([^)]*\)/, "")
    gsub(/X[0-9]+/, "X")
    n = split($0, l, / [|] /)
    for (i = 1; i <= n; i++) {
      gsub(/ /, "", l[i])
      if (match(l[i], /!?=/)) {
        a = substr(l[i], 1, RSTART - 1)
        o = substr(l[i], RSTART, RLENGTH)
        b = substr(l[i], RSTART + RLENGTH)
        l[i] = (a "" > b "") ? b o a : a o b
      }
      for (j = i; j > 1 && l[j - 1] "" > l[j] ""; j--) {
        t = l[j]; l[j] = l[j - 1]; l[j - 1] = t
      }
    }
    r = l[1]
    for (i = 2; i <= n; i++) {
      r = r "|" l[i]
    }
    print r
  }'
}

run() {
  cd "$1"
  local lane first
  lane=$(sed -n 's/^% lane //p' case)
  first=$(sed -n 's/^% first //p' case)
  grep '^cnf(\|^tff(' case > input
  sed -n 's/^= //p' case > want
  if [ -n "$first" ]; then
    export THVM_ATP_FOF_SAT=$((4 * first))   # a turn that splits a clause is a step too
  fi
  THVM_TPTP_LANE=$lane timeout 9 "$solver" --proof --wall=4 input > out 2> trace || true
  canon < trace | sed -n "1,${first:-\$}p" > got
  if ! cmp -s want got; then
    echo "FAIL $(sed -n 's/^% case //p' case) $(sed -n 's/^% strategy //p' case)"
    diff want got | head -5
    return
  fi
  if grep -q '^% SZS status Unsatisfiable ' out; then
    sed -n '/^% SZS output start/,/^% SZS output end/p' out > proof
    timeout 14 "$checker" --check --szs proof > check 2>&1 || true
    if ! grep -q '^% SZS status VerifiedGood ' check; then
      echo "FAIL $(sed -n 's/^% case //p' case): proof not verified"
      return
    fi
    echo refuted
    return
  fi
  if grep -q '^% refuted$' case; then
    echo "FAIL $(sed -n 's/^% case //p' case): not refuted"
    return
  fi
  if [ -n "$first" ]; then
    echo followed
    return
  fi
  echo saturated
}
export -f canon run

awk -v d="$stage" '/^% case / { n++; dir = d "/" n; system("mkdir -p " dir); f = dir "/case" }
  n { print > f }' "$root/tests/atp/data/inproc/vampire_activations.txt"
want=$(grep -c '^% case ' "$root/tests/atp/data/inproc/vampire_activations.txt")
printf '%s\n' "$stage"/*/ | xargs -P 8 -I{} bash -c 'run {}' > "$stage/rows"
if grep -v '^refuted$\|^saturated$\|^followed$' "$stage/rows"; then
  exit 1
fi
test "$(wc -l < "$stage/rows")" -eq "$want"
grep -q '^refuted$' "$stage/rows"
grep -q '^saturated$' "$stage/rows"
echo "vampire activations: $want sets, $(grep -c '^refuted$' "$stage/rows") refuted and replayed"
