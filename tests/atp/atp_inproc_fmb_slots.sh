#!/bin/bash
# The in-process FOF/CNF portfolio (tptp_solve section 6 in
# wl/THVMLink/CSource/thvmlink_tptp.c) gives the finite model builder's
# multi-sorted search a slot of its own (lane fmb-ms) right after the first
# fmb slot, only when a sort is fixed at a constant count past the size the
# single-sorted search reached (fmb_ms_promising in tools/atp_cli/fmb.c).
# KRS182+1 fixes its status sort at 19 elements with the climb near 9: the
# model is claimed before any clausal lane, by that slot or, on a fast
# machine, already by the first.  SWV458+1, a theorem, fixes a sort at 5
# with the climb past 12: no such slot runs, and a clausal lane proves it.
#
# The late slot after the clausal lanes skips a climb that refuted every
# size up to 9 and past its constants, on input that is not monotone and
# with no multi-sorted vector left (fmb_deep).  LAT194-1's lattice
# identities refute sizes 1 to 11 in the first slot: the first slot is its
# only fmb lane, and the unit-equality lanes that follow prove it (their
# trace lines name them ueq-NAME).
#
# On a pure unit-equality problem the completion steps leave the finder's
# resume its slot: LAT101-1 is satisfiable, no completion lane gives up on
# it, and its model takes the resume 0.04 s.  Steps that filled 0.96 of a
# 15 s wall left the resume nothing, and it timed out.  At a 15 s wall the
# resume's slot is 0.22 of it, 3.3 s: LAT122-1 has no model within 15 s, so
# its resume runs to the end of its slot.  The slot was 1.2 s while the
# portfolio took the wall the load left (under 15 s) for a shorter one.
# Without a conjecture the late slot in section 6 takes 0.20 of the wall:
# GRP049-1 (a single group axiom, 2 clauses) has no model, and the
# completion lanes after the slot prove it, ueq-wm at about 13.5 s of a
# 15 s wall; with 0.28 of the wall (4.2 s) the slot left them until 14.1 s.
# The problems are TPTP's, their axioms inlined (tests/atp/data/inproc_fmb/).
#
# Usage: tests/atp/atp_inproc_fmb_slots.sh [bin/tptp_inproc]
#   WALL (default 30) is the portfolio's --wall; the slots are fractions of
#   it.  Build the binary with
#   make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/bin/tptp_inproc}
WALL=${WALL:-30}
DATA=$ROOT/tests/atp/data/inproc_fmb
fail=0

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$DATA/KRS182+1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "CounterSatisfiable" ] || { [ "$winner" != "fmb-ms" ] && [ "$winner" != "fmb" ]; }; then
  echo "  FAIL: KRS182+1 gives ${status:-no status} (lane ${winner:-none}), not CounterSatisfiable by fmb or fmb-ms"
  fail=1
else
  echo "  ok: KRS182+1 is claimed by lane $winner"
fi

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$DATA/SWV458+1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ] || printf '%s\n' "$out" | grep -q '^tptp lane fmb-ms '; then
  echo "  FAIL: SWV458+1 gives ${status:-no status}, or ran the multi-sorted slot"
  fail=1
else
  echo "  ok: SWV458+1 is proved with no multi-sorted slot"
fi

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$DATA/LAT194-1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
nfmb=$(printf '%s\n' "$out" | grep -c '^tptp lane fmb')
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ] || [ "$nfmb" -ne 1 ] || [ "${winner#ueq-}" = "$winner" ]; then
  echo "  FAIL: LAT194-1 gives ${status:-no status} with $nfmb fmb lanes (lane ${winner:-none}), not Unsatisfiable by a ueq- lane with the first slot alone"
  fail=1
else
  echo "  ok: LAT194-1 is refuted by lane $winner with no late fmb slot"
fi

out=$("$BIN" --wall=15 "$DATA/LAT101-1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Satisfiable" ]; then
  echo "  FAIL: LAT101-1 gives ${status:-no status} at --wall=15, not Satisfiable by the resume"
  fail=1
else
  echo "  ok: LAT101-1 is Satisfiable at --wall=15"
fi

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall=15 "$DATA/LAT122-1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
slot=$(printf '%s\n' "$out" | awk '$1 == "tptp" && $3 == "fmb-resume" { sub(/\.\.$/, "", $4); printf "%.2f", $5 - $4 }')
if [ "$status" != "Satisfiable" ] && ! awk -v s="${slot:-0}" 'BEGIN { exit !(s >= 2.5) }'; then
  echo "  FAIL: LAT122-1's fmb resume runs ${slot:-no} s at --wall=15, not its 3.3 s slot"
  fail=1
else
  echo "  ok: LAT122-1's fmb resume runs ${slot:-?} s at --wall=15 (${status:-no status})"
fi

out=$(THVM_TPTP_TRACE=1 "$BIN" --wall=15 "$DATA/GRP049-1.p" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
slot=$(printf '%s\n' "$out" | awk '$1 == "tptp" && $3 == "fmb-resume" { sub(/\.\.$/, "", $4); printf "%.2f", $5 - $4 }')
if [ "$status" != "Unsatisfiable" ] || [ "${winner#ueq-}" = "$winner" ] ||
   ! awk -v s="${slot:-9}" 'BEGIN { exit !(s <= 3.2) }'; then
  echo "  FAIL: GRP049-1 gives ${status:-no status} (lane ${winner:-none}) after a ${slot:-no} s late slot at --wall=15"
  fail=1
else
  echo "  ok: GRP049-1 is proved by lane $winner after a $slot s late slot at --wall=15"
fi

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_fmb_slots: ok"
