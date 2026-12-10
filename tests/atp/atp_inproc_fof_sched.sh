#!/bin/bash
# The in-process FOF/CNF portfolio (tptp_solve section 6 in
# wl/THVMLink/CSource/thvmlink_tptp.c) runs the age-depth lanes
# FOF_SUP_VAMP_SINE (vamp-s-*) after FOF_SUP_VAMP.  COL043-2 of TPTP (a
# combinator fixed point, 4 clauses) is proved by vamp-s-urr in a fraction
# of a second, and within 15 s by no earlier lane of the portfolio but
# vamp-urr, which proves it under Vampire's order (TPTP_VORDER_LANES).  The
# lane vamp-s-urr alone (THVM_TPTP_LANE) proves it too.
#
# Usage: tests/atp/atp_inproc_fof_sched.sh [bin/tptp_inproc]
#   WALL (default 30) is the portfolio's --wall; the lanes' slices are
#   fractions of it.  Build the binary with
#   make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/bin/tptp_inproc}
WALL=${WALL:-30}
PROB=$ROOT/tests/atp/data/fof/COL043-2.p
fail=0

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$PROB" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: the portfolio gives ${status:-no status} on COL043-2 at --wall=$WALL"
  fail=1
else
  echo "  ok: the portfolio proves COL043-2 (lane ${winner:-?})"
fi

status=$(THVM_TPTP_LANE=vamp-s-urr "$BIN" --wall=10 "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: the lane vamp-s-urr alone gives ${status:-no status} on COL043-2"
  fail=1
else
  echo "  ok: the lane vamp-s-urr alone proves COL043-2"
fi

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_fof_sched: ok"
