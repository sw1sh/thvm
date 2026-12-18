#!/usr/bin/env bash
# The lanes of TPTP_UEQ_FOLLOW (thirteen of Vampire's strategies for unit
# equality, taking its order of search) prove problems the completion steps
# leave:
#   each alone by name (--ueq-lane): ueq-vamp-ikws COL037-1, ueq-vamp-plsq and
#     ueq-vamp-slsq LAT392-1, ueq-vamp-ufreq COL042-10, ueq-vamp-cfreq
#     GRP656-10, ueq-vamp-ufirst PUZ164-1, ueq-vamp-cmin COL006-5,
#     ueq-vamp-s2a GRP772-1, ueq-vamp-anc LAT391-1, ueq-vamp-slsq64 MVA008-1,
#     ueq-vamp-ott-arity LAT164-1, ueq-vamp-ott-avsq ROB005-1,
#     ueq-v25-39 (entry 39 of Vampire's 2025 schedule) ANA133-1, ueq-v25-01
#     (erd=off, which reloads the problem without equality resolution)
#     GRP770-1 and ueq-v25-21 (its own clausifier settings) RNG025-5;
#   in the portfolio, after the completion steps: COL037-1 (past the model
#     finder's resume), PUZ164-1, COL006-5, LAT391-1 and ANA133-1, which no
#     step before them proves. GRP772-1 is not among them: on a machine that
#     gives the job a whole core kws-prec proves it at 2.3 s of its 3.3 s
#     slot. Nor is COL042-10: ueq-vamp-ufreq proves it at the end of its
#     0.09 s slot, near 13.5 s, so the machine's speed decides it.
# A reload keeps which clauses came from an include: on REL017-3, whose
#   axioms are included, ueq-v25-28 (sos=included) takes the same first 40
#   activations in the portfolio, after ueq-v25-21 and ueq-v25-01 reloaded
#   the problem, as alone.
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
ueq-v25-01 GRP770-1
ueq-v25-21 RNG025-5
EOF

for prob in COL037-1 PUZ164-1 COL006-5 LAT391-1 ANA133-1; do
  timeout 30 "$solver" --wall=15 "$data/$prob.p" > "$stage/$prob.out" 2> "$stage/$prob.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$prob.out"
  grep -Eq '^tptp lane ueq-v(amp|25)-[a-z0-9-]+ .* r=1$' "$stage/$prob.trace"
done
grep -q '^tptp lane fmb-resume ' "$stage/COL037-1.trace"

# Its includes resolve under $TPTP (Axioms/).
export TPTP=$root/tests/atp/data/ueq-inc
inc=$TPTP/REL017-3.p
first40='/\[TG\] predicates:/ { n = 0 } /\[TG\] active:/ && n < 40 { b[n++] = $0 }
         /^tptp lane ueq-v25-28 / { for (i = 0; i < n; i++) print b[i]; exit }'
THVM_FOL_TRACE_GIVEN=1 timeout 30 "$solver" --ueq-lane=ueq-v25-28 --wall=2 "$inc" \
  > /dev/null 2> "$stage/alone.trace" || true
THVM_FOL_TRACE_GIVEN=1 timeout 30 "$solver" --wall=15 "$inc" > /dev/null 2> "$stage/inc.trace"
grep -q '^tptp load erd_off=1' "$stage/inc.trace"
awk "$first40" "$stage/alone.trace" > "$stage/alone.tg"
awk "$first40" "$stage/inc.trace" > "$stage/inc.tg"
[ "$(wc -l < "$stage/alone.tg")" -eq 40 ]
cmp -s "$stage/alone.tg" "$stage/inc.tg"
echo 'Vampire-following unit equality lanes passed'
