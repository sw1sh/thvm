#!/usr/bin/env bash
# A large typed problem is loaded once for all the lanes that follow Vampire:
# each leaves out the theory axioms that its own theory_axioms does.
#
# Usage: tests/atp/atp_inproc_shared_load.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
n=9000
{
  echo 'tff(p_type, type, p: ($int * $int) > $o).'
  echo 'tff(g_type, type, g: $int > $int).'
  for ((i = 0; i <= n; i++)); do
    echo "tff(c${i}_type, type, c$i: \$int)."
  done
  for ((i = 0; i < n; i++)); do
    echo "tff(a$i, axiom, ! [X: \$int] : (p(X, c$i) | \$less(\$sum(X, c$((i + 1))), g(X))))."
  done
  echo 'tff(goal, conjecture, ? [X: $int] : ! [Y: $int] : (p(X, Y) & ~ p(Y, g(X)))).'
} > "$tmp/input.p"
THVM_TPTP_TRACE=1 timeout 30 "$solver" --wall=12 "$tmp/input.p" > "$tmp/out" 2> "$tmp/trace" || true
fail() {
  grep -aE '^(tptp (load|slot|lane)|% SZS)' "$tmp/trace" "$tmp/out" | cut -c1-200 | head -60 >&2
  echo "shared typed load: $1" >&2
  exit 1
}
grep -aq '^tptp load tfa_axioms=3,' "$tmp/trace" || fail 'no load with every theory axiom'
[ "$(grep -ac '^tptp load tfa_axioms=' "$tmp/trace")" = 1 ] || fail 'loaded again for other theory axioms'
# On, some and off: the formulas of the input with all, three and none of the axioms.
grep -a '^tptp lane clauses:' "$tmp/trace" | sed 's/.* of \([0-9]*\) formula.*/\1/' | sort -un > "$tmp/counts"
off=$((n + 1))
grep -qx "$off" "$tmp/counts" || fail 'no lane without theory axioms'
grep -qx "$((off + 3))" "$tmp/counts" || fail 'no lane with the order axioms alone'
[ "$(tail -1 "$tmp/counts")" -gt "$((off + 3))" ] || fail 'no lane with every theory axiom'
echo 'inproc shared typed load: ok'
