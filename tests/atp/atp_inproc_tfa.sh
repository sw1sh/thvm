#!/bin/bash
# The in-process TFA portfolio (tptp_solve's TFA branch in
# wl/THVMLink/CSource/thvmlink_tptp.c) on ARI603_1 of TPTP: from
# X < f(X) for every X, Y < Z + f(X) for some X.  The refutation resolves
# the negated conjecture down to ~(sk0 < X + sk1), which fails once X is
# large enough: src/fol/arith.c drops that literal (the lone-variable
# rule), and the first-stage attempt vamp-lpo-sac on the full-axiom
# encoding proves the problem in a fraction of a second.  Without the
# rule the portfolio relied on an unsimplified int_sum(int_0, f(X)) that
# the evaluation now folds away, and timed out.
#
# Usage: tests/atp/atp_inproc_tfa.sh [bin/tptp_inproc] [bin/FindProof]
#   WALL (default 15) is the portfolio's --wall.  Build the binaries with
#   make bin/tptp_inproc bin/FindProof WL_INCLUDE=<directory holding
#   WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/bin/tptp_inproc}
CLI=${2:-$ROOT/bin/FindProof}
WALL=${WALL:-15}
PROB=$ROOT/tests/atp/data/tfa/ARI603_1.p
fail=0

status=$("$BIN" --wall="$WALL" "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ]; then
  echo "  FAIL: the portfolio gives ${status:-no status} on ARI603_1 at --wall=$WALL"
  fail=1
else
  echo "  ok: the portfolio proves ARI603_1"
fi

status=$("$CLI" --fof-sup=1 --fof-sup-only=vamp-lpo-sac --tfa-axioms=0 --wall=2 --szs "$PROB" \
         2>/dev/null | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ]; then
  echo "  FAIL: the attempt vamp-lpo-sac alone gives ${status:-no status} on ARI603_1"
  fail=1
else
  echo "  ok: the attempt vamp-lpo-sac alone proves ARI603_1"
fi

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_tfa: ok"
