#!/usr/bin/env bash
# Usage: tests/atp/atp_inproc_loss_telemetry.sh [bin/tptp_inproc]
set -euo pipefail
inproc=${1:-bin/tptp_inproc}
problem=$(cd "$(dirname "$0")" && pwd)/data/inproc_lanes/clause_loss_telemetry.p
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

THVM_TPTP_TRACE=1 THVM_ATP_FOF_SAT=6 THVM_ATP_RSS_ABORT_MB=2048 \
  THVM_TPTP_LANE='cfg:avatar=0,sup=1,sims_off=1,select=3,vorder=1' \
  "$inproc" --wall=5 "$problem" > "$tmp/out" 2> "$tmp/trace"
grep -q '^% SZS status Timeout ' "$tmp/out"
grep -Eq '^tptp lane cfg: undecided, [1-9][0-9]* clause[(]s[)], steps-bounded$' "$tmp/trace"
grep -Eq '^tptp lane cfg +.* steps 6 r=0$' "$tmp/trace"
grep -E '^tptp lane cfg +lost ' "$tmp/trace" | awk '{$1=$1; print}' > "$tmp/reasons"
printf '%s\n' 'tptp lane cfg lost lits 1' 'tptp lane cfg lost vars 1' \
  'tptp lane cfg lost vtree 11' | diff -u - "$tmp/reasons"
echo 'inproc loss telemetry: ok'
