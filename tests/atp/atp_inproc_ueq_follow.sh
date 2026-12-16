#!/usr/bin/env bash
# The lanes of TPTP_UEQ_FOLLOW (three of Vampire's Discount strategies for
# unit equality, taking its order of search) prove problems the completion
# steps leave:
#   each alone by name (--ueq-lane): ueq-vamp-ikws COL037-1, ueq-vamp-plsq and
#     ueq-vamp-slsq LAT392-1;
#   in the portfolio, after the completion steps and the model finder's
#     resume: COL037-1, which no step before them proves.
#
# Usage: tests/atp/atp_inproc_ueq_follow.sh [bin/tptp_inproc]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
data=$root/tests/atp/data/ueq
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1

while read -r lane prob; do
  timeout 30 "$solver" --ueq-lane="$lane" --wall=15 "$data/$prob.p" > "$stage/$lane.out" 2> "$stage/$lane.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$lane.out"
  grep -Eq "^tptp lane $lane .* r=1\$" "$stage/$lane.trace"
done <<'EOF'
ueq-vamp-ikws COL037-1
ueq-vamp-plsq LAT392-1
ueq-vamp-slsq LAT392-1
EOF

timeout 30 "$solver" --wall=15 "$data/COL037-1.p" > "$stage/portfolio.out" 2> "$stage/portfolio.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/portfolio.out"
grep -Eq '^tptp lane ueq-vamp-[a-z]+ .* r=1$' "$stage/portfolio.trace"
grep -q '^tptp lane fmb-resume ' "$stage/portfolio.trace"
echo 'Vampire-following unit equality lanes passed'
