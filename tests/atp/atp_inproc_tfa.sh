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
# After FOF_SUP_VAMP the TFA branch runs TPTP_TFA_VCASC_LANES, two of
# Vampire's casc strategies for TFA without their z3 (sas=z3).  SWW577_2 of
# TPTP (Bellman-Ford's verification condition, 301 formulas) is proved by
# vc-tfa-dis+1010_16 alone in about 0.45 s, and by no other lane of the TFA
# portfolio at 15 s.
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

SPROB=$ROOT/tests/atp/data/tfa/SWW577_2.p
out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$SPROB" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "Theorem" ] || [ "$winner" != "vc-tfa-dis+1010_16" ]; then
  echo "  FAIL: the portfolio gives ${status:-no status} on SWW577_2 (lane ${winner:-none}), not a proof by vc-tfa-dis+1010_16"
  fail=1
else
  echo "  ok: the portfolio proves SWW577_2 (lane $winner)"
fi

status=$(THVM_TPTP_LANE=vc-tfa-dis+1010_16 "$BIN" --wall=10 "$SPROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ]; then
  echo "  FAIL: the lane vc-tfa-dis+1010_16 alone gives ${status:-no status} on SWW577_2"
  fail=1
else
  echo "  ok: the lane vc-tfa-dis+1010_16 alone proves SWW577_2"
fi

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_tfa: ok"
