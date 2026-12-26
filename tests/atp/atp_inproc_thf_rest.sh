#!/usr/bin/env bash
# The higher-order lanes take the wall that the first-order encoding leaves
# (hol_run_rest in tools/atp_cli/hol_lane.c): when the encoding is refused as
# too large, and when every lane of the schedule ends early.
# Usage: atp_inproc_thf_rest.sh TPTP [bin/tptp_inproc or bin/FindProof]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
export TPTP=${1:?TPTP directory}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -r -- "$d"' EXIT
one=
case $("$prover" --help 2>&1 | head -n 40) in *--szs*) one="--szs --cores=1" ;; esac

# AXIOMS formulas over f applied 2^LEVELS times to c, each written as LEVELS
# nested applications of ^[F,X]: F@(F@X). The goal does not follow.
awk -v n="${AXIOMS:-1000}" -v k="${LEVELS:-11}" 'BEGIN {
  print "thf(f,type,f: $i > $i).\nthf(c,type,c: $i).\nthf(q,type,q: $i > $o)."
  t = "f"
  for (i = 0; i < k; i++) {
    t = "( ^ [F: $i > $i,X: $i] : ( F @ ( F @ X ) ) @ " t " )"
  }
  for (i = 0; i < n; i++) {
    printf "thf(p%d,type,p%d: $i > $o).\nthf(a%d,axiom,( p%d @ ( %s @ c ) )).\n", i, i, i, i, t
  }
  print "thf(goal,conjecture,( q @ c ))."
}' > "$d/large.p"
THVM_TPTP_TRACE=1 timeout 20 "$prover" $one --proof --wall=6 "$d/large.p" > "$d/out" 2> "$d/log"
grep -q '^% SZS status \(Timeout\|GaveUp\) ' "$d/out" || { echo "large: $(grep -m1 SZS "$d/out")"; exit 1; }
awk '/^tptp THF without a first-order encoding/ { on = 1; next }
     on && /^tptp lane +hol-/                   { n++ }
     END { exit !n }' "$d/log" || { echo "large: no lane after the encoding"; exit 1; }

# Every encoding of this one saturates within 2 s.
name='NUN024^1'
THVM_TPTP_TRACE=1 timeout 20 "$prover" $one --proof --wall=15 "$TPTP/Problems/NUN/$name.p" > "$d/out" 2> "$d/log"
if ! grep -q '^% SZS status Theorem ' "$d/out"; then
  awk '/^tptp lane +hol-/ { if (sub(/.*\.\. */, "") && $1 > last) last = $1 }
       END { if (last < 12) { print "wall left: the last lane ended at " last + 0 " s"; exit 1 } }' "$d/log"
fi
echo 'atp_inproc_thf_rest: ok'
