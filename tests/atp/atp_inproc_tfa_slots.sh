#!/usr/bin/env bash
# On typed arithmetic the fitted slots run first. Slots in a row that want the
# same theory axioms take one load of the problem, and the lanes after the
# table get the phase's own load back.
#
# Usage: tests/atp/atp_inproc_tfa_slots.sh [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1
# The proof needs 1001 steps.
cat > "$d/input" <<'END'
tff(f_type,type,f: $int > $int).
tff(p_type,type,p: $int > $o).
tff(step,axiom,! [X: $int] : ( p(X) => p(f(X)) )).
tff(grow,axiom,! [X: $int] : $less(X,f(X))).
tff(start,axiom,p(0)).
tff(goal,conjecture,? [X: $int] : ( p(X) & $greater(X,1000) )).
END
timeout 14 "$solver" --wall=6 "$d/input" > /dev/null 2> "$d/log" || true
line() {
  awk -v re="^tptp lane $1 " '$0 ~ re { print NR; exit }' "$d/log"
}
first=$(awk '/^tptp lane [a-z-]+[^ ]* +[0-9.]+/ { print $3; exit }' "$d/log")
[[ $first == vamp-urr ]] || { echo "first lane: ${first:-none}"; exit 1; }
one=$(line 'vt-dis[+]1010_1') two=$(line 'vt-dis[+]11_1') last=$(line 'vamp-lpo-sac')
[[ -n $one && -n $two && -n $last ]] || { echo "slots at ${one:-none}, ${two:-none}, ${last:-none}"; exit 1; }
loads=$(awk -v a="$one" -v b="$two" 'NR > a && NR < b && /^tptp load/' "$d/log" | wc -l)
[[ $loads -eq 0 ]] || { echo "$loads load(s) between two slots with the same axioms"; exit 1; }
# axioms N: the theory axioms in place at line N of the log.
axioms() {
  awk -v n="$1" 'NR < n && /^tptp load tfa_axioms=/ { split($3, a, /[=,]/); v = a[2] } END { print v + 0 }' "$d/log"
}
next=$(awk -v n="$last" 'NR > n && /^tptp lane [a-z]/ && !/lost|undecided|clauses/ { print NR; exit }' "$d/log")
[[ -n $next && $(axioms "$next") == $(axioms "$(line vamp-urr)") ]] ||
  { echo "after the table: axioms $(axioms "${next:-0}")"; exit 1; }

timeout 14 "$solver" --wall=6 "$root/tests/atp/data/tfa/DAT329_1.p" 2> "$d/log" | grep -q 'SZS status Unsatisfiable'
echo 'atp_inproc_tfa_slots: ok'
