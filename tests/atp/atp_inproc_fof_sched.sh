#!/bin/bash
# The in-process FOF/CNF portfolio (tptp_solve section 6 in
# tools/atp_cli/tptp_portfolio.c) runs the age-depth lanes
# FOF_SUP_VAMP_SINE (vamp-s-*) after FOF_SUP_VAMP.  LAT030-1 of TPTP (a
# single axiom for weakly associative lattices, 2 clauses) is proved by
# vamp-s-n10w alone in 228 given-clause steps, under 0.1 s.  The portfolio
# proves it too, with the short clausal lane cnf-age that now runs first.
# COL043-2 (a combinator fixed point, 4
# clauses) is proved by the lane vamp-s-urr alone (THVM_TPTP_LANE), and so
# does the same configuration spelled out by its fields
# (THVM_TPTP_LANE=cfg:..., which tools/casc/vstrat.py spec writes from a
# Vampire strategy string); a spec with an unknown field is an Error.
#
# After FOF_SUP_VAMP the portfolio runs TPTP_VCASC_LANES, Vampire 5.0.1's
# casc strategies as the engine runs them.  SEU058+1 of TPTP (Mizar's
# funct_1 theorem 137, 38 formulas) is proved by vc-lrs+10_3 alone in 184
# given-clause steps, about 0.02 s, and by no other lane of the portfolio
# within 15 s: the portfolio proves it only when it reaches that list.
# TPTP_VCASC2_LANES follows: LCL895+1 (an equational hoop theorem, 9
# formulas) is proved by vc-dis+1011_93 alone in about 0.05 s, and the
# portfolio without that list times out on it at a 30 s wall.
# TPTP_VORDER_DUAL_LANES follows, a lane of FOF_SUP_VAMP and one of
# FOF_SUP_VAMP_XTRA in the other mode of Vampire's passive container and
# generation order: at a 15 s wall
# vamp-lpo-sac-vo (with them) proves NUM860+1 (14 formulas) and
# vamp-x-urrs2a-nv (without them) proves PRO002+3 (69 formulas), each alone
# too.  In the portfolio focus-active proves PRO002+3 earlier, from premises
# selected as formulas.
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

LAT=$ROOT/tests/atp/data/fof/LAT030-1.p
out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$LAT" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
case "$status:$winner" in
  Unsatisfiable:?*)
    echo "  ok: the portfolio proves LAT030-1 (lane $winner)" ;;
  *)
    echo "  FAIL: the portfolio gives ${status:-no status} on LAT030-1 at --wall=$WALL (lane ${winner:-none})"
    fail=1 ;;
esac

status=$(THVM_TPTP_LANE=vamp-s-n10w "$BIN" --wall=10 "$LAT" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: the lane vamp-s-n10w alone gives ${status:-no status} on LAT030-1"
  fail=1
else
  echo "  ok: the lane vamp-s-n10w alone proves LAT030-1"
fi

status=$(THVM_TPTP_LANE=vamp-s-urr "$BIN" --wall=10 "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: the lane vamp-s-urr alone gives ${status:-no status} on COL043-2"
  fail=1
else
  echo "  ok: the lane vamp-s-urr alone proves COL043-2"
fi

SPEC='cfg:select=4,avatar=1,discount=1,fsr=1,urr=2,no_br=1,age_depth=1,awr=1:1'
status=$(THVM_TPTP_LANE="$SPEC" "$BIN" --wall=10 "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: vamp-s-urr spelled out as $SPEC gives ${status:-no status} on COL043-2"
  fail=1
else
  echo "  ok: vamp-s-urr spelled out by its fields proves COL043-2"
fi

# The knobs Vampire's strategies set that the engine also reads from THVM_FOL_*.
status=$(THVM_TPTP_LANE="$SPEC,vq=1,lcm=1,drc=1,doe=1,bs_off=1" "$BIN" --wall=10 "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Unsatisfiable" ]; then
  echo "  FAIL: the spec with vq, lcm, drc, doe and bs_off gives ${status:-no status} on COL043-2"
  fail=1
else
  echo "  ok: the spec with vq, lcm, drc, doe and bs_off proves COL043-2"
fi

status=$(THVM_TPTP_LANE='cfg:select=4,nosuchfield=1' "$BIN" --wall=10 "$PROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Error" ]; then
  echo "  FAIL: a spec with an unknown field gives ${status:-no status}, not Error"
  fail=1
else
  echo "  ok: a spec with an unknown field is an Error"
fi

VPROB=$ROOT/tests/atp/data/fof/SEU058+1.p
out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$VPROB" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "Theorem" ] || [ "${winner#vc-}" = "$winner" ]; then
  echo "  FAIL: the portfolio gives ${status:-no status} on SEU058+1 (lane ${winner:-none}), not a proof by a vc- lane"
  fail=1
else
  echo "  ok: the portfolio proves SEU058+1 (lane $winner)"
fi

status=$(THVM_TPTP_LANE=vc-lrs+10_3 "$BIN" --wall=10 "$VPROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ]; then
  echo "  FAIL: the lane vc-lrs+10_3 alone gives ${status:-no status} on SEU058+1"
  fail=1
else
  echo "  ok: the lane vc-lrs+10_3 alone proves SEU058+1"
fi

LPROB=$ROOT/tests/atp/data/fof/LCL895+1.p
out=$(THVM_TPTP_TRACE=1 "$BIN" --wall="$WALL" "$LPROB" 2>&1)
status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
if [ "$status" != "Theorem" ] || [ "$winner" != "vc-dis+1011_93" ]; then
  echo "  FAIL: the portfolio gives ${status:-no status} on LCL895+1 (lane ${winner:-none}), not a proof by vc-dis+1011_93"
  fail=1
else
  echo "  ok: the portfolio proves LCL895+1 (lane $winner)"
fi

status=$(THVM_TPTP_LANE=vc-dis+1011_93 "$BIN" --wall=10 "$LPROB" 2>/dev/null |
         sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
if [ "$status" != "Theorem" ]; then
  echo "  FAIL: the lane vc-dis+1011_93 alone gives ${status:-no status} on LCL895+1"
  fail=1
else
  echo "  ok: the lane vc-dis+1011_93 alone proves LCL895+1"
fi

# problem:lane:portfolio winner
for pl in NUM860+1:vamp-lpo-sac-vo:vamp-lpo-sac-vo PRO002+3:vamp-x-urrs2a-nv:focus-active; do
  p=${pl%%:*}
  lane=${pl#*:}
  first=${lane#*:}
  lane=${lane%%:*}
  out=$(THVM_TPTP_TRACE=1 "$BIN" --wall=15 "$ROOT/tests/atp/data/fof/$p.p" 2>&1)
  status=$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
  winner=$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)
  if [ "$status" != "Theorem" ] || [ "$winner" != "$first" ]; then
    echo "  FAIL: the portfolio gives ${status:-no status} on $p at --wall=15 (lane ${winner:-none}), not a proof by $first"
    fail=1
  else
    echo "  ok: the portfolio proves $p (lane $winner)"
  fi
  status=$(THVM_TPTP_LANE=$lane "$BIN" --wall=10 "$ROOT/tests/atp/data/fof/$p.p" 2>/dev/null |
           sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
  if [ "$status" != "Theorem" ]; then
    echo "  FAIL: the lane $lane alone gives ${status:-no status} on $p"
    fail=1
  else
    echo "  ok: the lane $lane alone proves $p"
  fi
done

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_fof_sched: ok"
