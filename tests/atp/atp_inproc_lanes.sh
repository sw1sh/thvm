#!/bin/bash
# In-process completion lanes (bin/tptp_inproc --ueq-lane=NAME runs one step
# of THVMLink's TFindProof["TPTP" -> ...] portfolio alone) report
# Unsatisfiable with a proof that FindProof --check verifies.  Each case
# once lost its proof or its run:
#   encompass GRP752-1: a lane records the trace past the default cap, as
#     FindProof --proof does;
#   unfold-tgt-bd GRP727-1: a lane records each definition's trace id, which
#     the proof's fold steps cite.
#
# Usage: tests/atp/atp_inproc_lanes.sh [bin/tptp_inproc [bin/FindProof]]
#   WALL (default 30) is each proof case's --wall.  Run from a built tree
#   (make bin/tptp_inproc bin/FindProof).
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
INPROC=${1:-$ROOT/bin/tptp_inproc}
FP=${2:-$ROOT/bin/FindProof}
WALL=${WALL:-30}
DATA=$ROOT/tests/atp/data/ueq
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

szs() {
  sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$1" | head -1
}

while read -r lane prob why; do
  "$INPROC" --ueq-lane="$lane" --wall="$WALL" --proof "$DATA/$prob.p" > "$TMP/$prob.out" 2>/dev/null
  status=$(szs "$TMP/$prob.out")
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$TMP/$prob.out" > "$TMP/$prob.proof"
  verdict=
  if [ -s "$TMP/$prob.proof" ]; then
    THVM_PROOFCHECK_WALL=60 "$FP" --szs --check "$TMP/$prob.proof" > "$TMP/$prob.check" 2>/dev/null
    verdict=$(szs "$TMP/$prob.check")
  fi
  if [ "$status" = Unsatisfiable ] && [ "$verdict" = VerifiedGood ]; then
    echo "  ok: $lane $prob ($why)"
  else
    echo "  FAIL: $lane $prob ($why): status ${status:-none}, proof check ${verdict:-none}"
    fail=1
  fi
done <<'EOF'
encompass GRP752-1 trace past the default cap
unfold-tgt-bd GRP727-1 definition trace ids
EOF
exit $fail
