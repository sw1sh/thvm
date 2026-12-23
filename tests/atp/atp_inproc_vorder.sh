#!/bin/bash
# The in-process portfolio (tools/atp_cli/tptp_portfolio.c) runs the
# clausal lanes named in TPTP_VORDER_LANES with Vampire's passive container
# and generation order (FofPpCfg.vorder, fof_lane_vampire_order).  SWV404+1
# of TPTP (its axioms inlined) is proved by the lane vamp-lrg alone in a
# few hundredths of a second with them, and not within 2 s without them;
# the proof must pass FindProof --check.
# NUM636^1 exercises the opt-in classic order for the higher-order
# comprehension phase, retaining the portfolio's regular slots.
#
# With TPTP set to a TPTP root, nine problems on which the order once
# answered against the TPTP status run with the lane that answered, alone,
# at --wall=15: the answer must agree with the status or be none, and a
# proof must pass FindProof --check.  SYN986+1.004 and the HWV problems
# hit the order's bounds (a conclusion deeper than its walker follows, a
# Skolem term or predicate past 64 arguments left without its binding);
# KRS278-1, KRS280-1, SYO602-1 and TOP052-1 a predicate or term past 64
# arguments the substitution trees did not take, so partners went missing.
#
# Usage: [TPTP=<TPTP root>] tests/atp/atp_inproc_vorder.sh [bin/tptp_inproc [bin/FindProof]]
#   Build the binaries with make bin/FindProof and
#   make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/bin/tptp_inproc}
FP=${2:-$ROOT/bin/FindProof}
PROB=$ROOT/tests/atp/data/inproc_lanes/SWV404+1.p
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

szs() {
  sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$1" | head -1
}

THVM_TPTP_LANE=vamp-lrg "$BIN" --wall=2 --proof "$PROB" > "$TMP/out" 2>/dev/null
status=$(szs "$TMP/out")
sed -n '/^% SZS output start/,/^% SZS output end/p' "$TMP/out" > "$TMP/proof"
verdict=
if [ -s "$TMP/proof" ]; then
  THVM_PROOFCHECK_WALL=60 "$FP" --szs --check "$TMP/proof" > "$TMP/check" 2>/dev/null
  verdict=$(szs "$TMP/check")
fi
if [ "$status" != Theorem ] || [ "$verdict" != VerifiedGood ]; then
  echo "  FAIL: vamp-lrg on SWV404+1 at --wall=2: status ${status:-none}, proof check ${verdict:-none}"
  exit 1
fi
echo "  ok: vamp-lrg proves SWV404+1 under Vampire's order (proof VerifiedGood)"

THVM_TPTP_HOL=0 THVM_TPTP_THF_CLASSIC=1 THVM_TPTP_TRACE=1 "$BIN" --wall=15 \
  "$ROOT/tests/atp/data/inproc_lanes/NUM636^1.p" > "$TMP/out" 2>&1
status=$(szs "$TMP/out")
winner=$(sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' "$TMP/out" | head -1)
if [ "$status" != Theorem ] || [ "$winner" != vamp-n10 ] ||
   ! grep -Fxq 'tptp THF comprehension order: classic' "$TMP/out"; then
  echo "  FAIL: classic-order THF phase on NUM636^1: status ${status:-none}, lane ${winner:-none}"
  exit 1
fi
echo "  ok: the classic-order THF phase proves NUM636^1 by vamp-n10"

# side STATUS: u for a refutation, s for a model, nothing otherwise.
side() {
  case "$1" in
    Theorem|Unsatisfiable|ContradictoryAxioms) echo u ;;
    Satisfiable|CounterSatisfiable) echo s ;;
  esac
}

if [ -n "${TPTP:-}" ]; then
  fail=0
  for pl in SYN/SYN986+1.004:vamp-lpo HWV/HWV082+1:vamp-lpo HWV/HWV082-1:vamp-lpo \
            HWV/HWV085-1:vamp-lpo HWV/HWV086+1:vamp-lpo KRS/KRS278-1:vamp-lpo \
            KRS/KRS280-1:vamp-lpo SYO/SYO602-1:vamp-lpo TOP/TOP052-1:vamp-sx-s10; do
    p=${pl%%:*}
    lane=${pl##*:}
    f=$TPTP/Problems/$p.p
    want=$(sed -n 's/^% Status *: *\([A-Za-z]*\).*/\1/p' "$f" | head -1)
    THVM_TPTP_LANE=$lane "$BIN" --wall=15 --proof "$f" > "$TMP/out" 2>/dev/null
    got=$(szs "$TMP/out")
    verdict=
    if [ "$(side "$got")" = u ]; then
      sed -n '/^% SZS output start/,/^% SZS output end/p' "$TMP/out" > "$TMP/proof"
      THVM_PROOFCHECK_WALL=60 "$FP" --szs --check "$TMP/proof" > "$TMP/check" 2>/dev/null
      verdict=$(szs "$TMP/check")
    fi
    ws=$(side "$want")
    gs=$(side "$got")
    if { [ -n "$gs" ] && [ "$gs" != "$ws" ]; } || { [ "$gs" = u ] && [ "$verdict" != VerifiedGood ]; }; then
      echo "  FAIL: $lane on ${p#*/}: ${got:-none} (TPTP $want)${verdict:+, proof check $verdict}"
      fail=1
    else
      echo "  ok: $lane on ${p#*/}: ${got:-none} (TPTP $want)"
    fi
  done
  if [ "$fail" != 0 ]; then
    exit 1
  fi
fi
echo "atp_inproc_vorder: ok"
