#!/bin/bash
# The flatterm normalizer's resumed redex scan (find_redex_ft_resume,
# src/atp/ft_norm.c) finds the redexes a rescan from the root finds, so a
# search is byte-identical either way: for each problem, one FindProof
# configuration with a step cap must report the same steps, rules and
# critical pairs with and without THVM_NO_FT_RESUME=1.
#
# Usage: tests/atp/atp_ft_resume.sh [bin/FindProof [problem ...]]
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FP=${1:-$ROOT/bin/FindProof}
shift $(( $# > 0 ? 1 : 0 ))
PROBS=("$@")
if [ ${#PROBS[@]} -eq 0 ]; then
  PROBS=("$ROOT/tests/atp/data/ueq/GRP670-1.p" "$ROOT/tests/atp/data/ueq/RNG130-1.p"
         "$ROOT/tests/atp/data/ueq/GRP727-1.p" "$ROOT/tests/atp/data/ueq/COL037-1.p")
fi
FLAGS="--preset=none --horn=0 --fof-sat=0 --cp-weight=0 --awr=4:1 --max-steps=400 --wall=120 --szs"
FAIL=0
summary() {
  grep -o "SZS status [A-Za-z]*\|steps=[0-9]* *rules=[0-9]* *cps=[0-9]*"
}
for p in "${PROBS[@]}"; do
  a=$("$FP" $FLAGS "$p" 2>&1 | summary)
  b=$(THVM_NO_FT_RESUME=1 "$FP" $FLAGS "$p" 2>&1 | summary)
  if [ -z "$a" ] || [ "$a" != "$b" ]; then
    echo "FAIL: $(basename "$p"): [$a] resumed vs [$b] rescanned"
    FAIL=1
  else
    echo "  ok: $(basename "$p"): $(tr '\n' ' ' <<<"$a")"
  fi
done
if [ "$FAIL" -ne 0 ]; then
  echo "atp_ft_resume: FAIL"
  exit 1
fi
echo "atp_ft_resume: ok"
