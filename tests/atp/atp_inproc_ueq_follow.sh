#!/usr/bin/env bash
# The lanes of TPTP_UEQ_FOLLOW (thirteen of Vampire's strategies for unit
# equality, taking its order of search) prove problems the completion steps
# leave:
#   each alone by name (--ueq-lane): ueq-vamp-ikws COL037-1, ueq-vamp-plsq and
#     ueq-vamp-slsq LAT392-1, ueq-vamp-ufreq COL042-10, ueq-vamp-cfreq
#     GRP656-10, ueq-vamp-ufirst PUZ164-1, ueq-vamp-cmin COL006-5,
#     ueq-vamp-s2a GRP772-1, ueq-vamp-anc LAT391-1, ueq-vamp-slsq64 MVA008-1,
#     ueq-vamp-ott-arity LAT164-1, ueq-vamp-ott-avsq ROB005-1,
#     ueq-v25-39 (entry 39 of Vampire's 2025 schedule) ANA133-1;
#   in the portfolio, after the completion steps: COL037-1 (past the model
#     finder's resume), COL042-10, PUZ164-1, COL006-5, LAT391-1 and
#     ANA133-1, which no step before them proves. GRP772-1 is not among
#     them: on a machine that gives the job a whole core kws-prec proves it
#     at 2.3 s of its 3.3 s slot.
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
ueq-vamp-ufreq COL042-10
ueq-vamp-cfreq GRP656-10
ueq-vamp-ufirst PUZ164-1
ueq-vamp-cmin COL006-5
ueq-vamp-s2a GRP772-1
ueq-vamp-anc LAT391-1
ueq-vamp-slsq64 MVA008-1
ueq-vamp-ott-arity LAT164-1
ueq-vamp-ott-avsq ROB005-1
ueq-v25-39 ANA133-1
EOF

for prob in COL037-1 COL042-10 PUZ164-1 COL006-5 LAT391-1 ANA133-1; do
  timeout 30 "$solver" --wall=15 "$data/$prob.p" > "$stage/$prob.out" 2> "$stage/$prob.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$prob.out"
  grep -Eq '^tptp lane ueq-v(amp|25)-[a-z0-9-]+ .* r=1$' "$stage/$prob.trace"
done
grep -q '^tptp lane fmb-resume ' "$stage/COL037-1.trace"
echo 'Vampire-following unit equality lanes passed'
