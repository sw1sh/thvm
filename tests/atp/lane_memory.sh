#!/bin/bash
# What a strategy of the in-process portfolio allocates goes back when the
# strategy ends.  The definitions a lane names in the formulas it clausifies
# kept a copy of the formula's variable names each, which no lane freed: on
# ITP007+5 a solve held 1 GB after 34 lanes, its limit, and the next table
# to grow was written through a null pointer.  Here every axiom has VARS variables and
# nested equivalences that get names, and what the solve holds after a lane
# may not grow with the number of lanes.
#
# Usage: tests/atp/lane_memory.sh [bin/FindProof]
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/bin/FindProof}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
awk -v AXIOMS=60 -v VARS=40 'BEGIN {
  for (a = 0; a < AXIOMS; a++) {
    v = ""; f = ""
    for (i = 0; i < VARS; i++) {
      v = v (i ? "," : "") "X" i
    }
    for (i = 0; i + 3 < VARS; i += 4) {
      f = f (i ? " | " : "") "(p" a "(X" i ",X" i + 1 ") <=> (q" a "(X" i + 2 ") <=> r" (a + 1) % AXIOMS "(X" i + 3 ",X" i ")))"
    }
    printf "fof(a%d, axiom, ![%s]: (%s)).\n", a, v, f
  }
  # Only infinite models, and no lane saturates.
  print "fof(up, axiom, ![X]: lt(X,s(X)))."
  print "fof(tr, axiom, ![X,Y,Z]: ((lt(X,Y) & lt(Y,Z)) => lt(X,Z)))."
  print "fof(ir, axiom, ![X]: ~ lt(X,X))."
  print "fof(q, axiom, ![X]: (q0(X) => q0(s(X))))."
  print "fof(goal, conjecture, ?[X]: (q0(X) & ~ q1(X) & r2(X,X)))."
}' > "$TMP/p.p"
THVM_TPTP_TRACE=1 "$BIN" --wall=12 --cores=1 --szs --proof "$TMP/p.p" > "$TMP/out" 2> "$TMP/err"
rc=$?
awk -v rc=$rc '$1 == "tptp" && $2 == "held" { n++; kb[n] = $(NF - 1) }
END {
  first = n >= 4 ? kb[4] : 0
  last = kb[n]
  printf "%d lanes, %d KB held after the fourth, %d KB after the last, exit %d\n", n, first, last, rc
  if (rc > 1 || n < 20 || last > first + 16384) {
    print "LANE MEMORY FAILED"
    exit 1
  }
  print "lane_memory: ok"
}' "$TMP/err"
