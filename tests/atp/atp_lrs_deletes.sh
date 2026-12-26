#!/bin/bash
# Vampire's LRS deletion options in the completion engine (--lrs with
# --lrs-lpd, --lrs-lrd=0, --lrs-lwlo; docs/ATP/vampire_port.md), on
# GRP670-1 under the kws-prec lane's flags and the deterministic work clock
# (THVM_ATP_WORK_CLOCK=steps), so every run prunes at the same selections.
# The proof takes about 0.9 s of the wall, twice that on a busy machine:
#   --lrs alone prunes the queue at each limit recompute and discards no new
#     pair (preempted=0);
#   --lrs-lpd discards new pairs over the weight limit before their
#     treatment, and the proof still checks;
#   --lrs-lpd --lrs-lrd=0 never prunes the queue (lrs=0) and only gates new
#     pairs, each of them lost to a bound, so a saturation would claim no
#     model (lost >= preempted);
#   --lrs-lwlo limits by the weight picks' share of the predicted selections
#     (4 of 5 under --awr=1:4), so its first horizon is below the plain one.
#
# Usage: tests/atp/atp_lrs_deletes.sh [bin/FindProof]
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FP=${1:-$ROOT/bin/FindProof}
PROB=$ROOT/tests/atp/data/ueq/GRP670-1.p
FLAGS="--preset=none --horn=0 --fof-sat=0 --def-unfold=1 --sym-prec=unary-frequency
       --kws=precedence --kmz --cp-weight=0 --awr=1:4 --canon-input=1 --tgt=1 --tgt-fold
       --backward-demod --forward-subsume --lrs --wall=2 --szs"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

# run NAME EXTRA...: the run's stdout and stderr in $TMP/NAME.out, its clock
# trace under $TMP/NAME.trace.
run() {
  local name=$1
  shift
  mkdir -p "$TMP/$name.trace"
  THVM_ATP_WORK_CLOCK=steps THVM_ATP_VERBOSE=1 THVM_ATP_CLOCK_TRACE="$TMP/$name.trace" \
    "$FP" $FLAGS "$@" "$PROB" > "$TMP/$name.out" 2>&1
}
status() { sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$TMP/$1.out" | head -1; }
retro() { sed -n 's/^ *dropped: joinable=.* lrs=\([0-9]*\)$/\1/p' "$TMP/$1.out" | head -1; }
preempted() { sed -n 's/^ *lrs: .*preempted=\([0-9]*\) .*/\1/p' "$TMP/$1.out" | head -1; }
lost() { sed -n 's/^ *lrs: .*lost=\([0-9]*\)$/\1/p' "$TMP/$1.out" | head -1; }
first_horizon() {
  cat "$TMP/$1.trace"/* 2>/dev/null | sed -n 's/^lrs .* horizon=\([0-9]*\) .*/\1/p' |
    awk '$1 > 0 { print; exit }'
}
check() {
  if [ "$1" = 1 ]; then
    echo "  ok: $2"
  else
    echo "  FAIL: $2"
    fail=1
  fi
}

run plain
run lpd --lrs-lpd --proof
run keep --lrs-lpd --lrs-lrd=0
run lwlo --lrs-lwlo

p=$(preempted plain); r=$(retro plain)
check "$([ "$(status plain)" = Unsatisfiable ] && [ "${p:-x}" = 0 ] && [ "${r:-0}" -gt 0 ] && echo 1)" \
  "--lrs prunes the queue (lrs=${r:-?}) and discards no new pair (preempted=${p:-?})"

p=$(preempted lpd)
sed -n '/^% SZS output start/,/^% SZS output end/p' "$TMP/lpd.out" > "$TMP/lpd.proof"
verdict=
if [ -s "$TMP/lpd.proof" ]; then
  verdict=$(THVM_PROOFCHECK_WALL=60 "$FP" --szs --check "$TMP/lpd.proof" 2>/dev/null |
            sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
fi
check "$([ "$(status lpd)" = Unsatisfiable ] && [ "${p:-0}" -gt 0 ] && [ "$verdict" = VerifiedGood ] && echo 1)" \
  "--lrs-lpd discards new pairs (preempted=${p:-?}) and its proof checks (${verdict:-none})"

p=$(preempted keep); r=$(retro keep); l=$(lost keep)
check "$([ "$(status keep)" = Unsatisfiable ] && [ "${r:-x}" = 0 ] && [ "${p:-0}" -gt 0 ] &&
        [ "${l:-0}" -ge "$p" ] && echo 1)" \
  "--lrs-lpd --lrs-lrd=0 never prunes the queue (lrs=${r:-?}) and loses each discard (preempted=${p:-?}, lost=${l:-?})"

hp=$(first_horizon plain); hw=$(first_horizon lwlo)
check "$([ -n "$hp" ] && [ -n "$hw" ] && [ "$hw" -lt "$hp" ] && echo 1)" \
  "--lrs-lwlo's first weight limit ${hw:-?} is below the plain ${hp:-?}"

exit $fail
