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
#     GRP770-1 and ueq-v25-21 (its own clausifier settings) RNG025-5.
#     Entries 40 and 41 use partial redundancy with separate SInE queues.
#     Entries 42 and 43 run limited resource search over the joint split;
#   in the portfolio, a clausal strategy proves ANA133-1, COL037-1,
#     COL042-10 and COL006-5. A short run of entry 39 proves PUZ164-1
#     before the long searches. atp_inproc_fmb_slots.sh checks the
#     model finder's resume on satisfiable inputs.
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
  test "$(grep -Ec "^tptp lane $lane .* setup " "$stage/$lane.trace")" -eq 1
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
ueq-v25-40 LAT076-1
ueq-v25-41 LAT140-1
ueq-v25-42 RNG027-8
ueq-v25-43 GRP196-1
EOF

for lane in ueq-v25-42 ueq-v25-43; do
  grep -Fq "clausal LRS $lane: weight_only=0 retroactive=0 admission=1 vq=1" "$stage/$lane.trace"
done

# Entry 21 introduces the two associative patterns before the goal closes.
THVM_FOL_TRACE_NEW=1 timeout 15 "$solver" --ueq-lane=ueq-v25-21 --wall=5 \
  "$data/RNG025-5.p" > "$stage/intro.out" 2> "$stage/intro.trace"
grep -Fq 'add(X0,add(X1,X2)) = sF0(X2,X0,X1) [function definition]' "$stage/intro.trace"
grep -Fq 'multiply(X0,multiply(X1,X2)) = sF1(X2,X0,X1) [function definition]' "$stage/intro.trace"

for prob in ANA133-1 COL037-1 COL042-10 COL006-5; do
  timeout 30 "$solver" --wall=15 "$data/$prob.p" > "$stage/$prob.out" 2> "$stage/$prob.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$prob.out"
  grep -Eq '^tptp lane ueq-v(amp|25)-[a-z0-9-]+ .* r=1$' "$stage/$prob.trace"
done
timeout 30 "$solver" --wall=15 "$data/PUZ164-1.p" > "$stage/PUZ164-1.out" 2> "$stage/PUZ164-1.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/PUZ164-1.out"
grep -Eq '^tptp lane ueq-v25-39 .* r=1$' "$stage/PUZ164-1.trace"
if grep -Eq '^tptp lane (ueq-v25-28|fmb) ' "$stage/PUZ164-1.trace"; then
  exit 1
fi

# Its includes resolve under $TPTP (Axioms/).
export TPTP=$root/tests/atp/data/ueq-inc
# Force a real input change on the lane that disables equality resolution.
# The other lanes recover exactly the original ground conjecture.
inc=$stage/reload.p
awk '/^    join/ {
       sub(/sk1/, "X")
       sub(/^    /, "    ( X != sk1 | ")
       sub(/ \)\./, " ) ).")
     } { print }' "$TPTP/REL017-3.p" > "$inc"
first40='/\[TG\] predicates:/ { n = 0 } /\[TG\] active:/ && n < 40 { b[n++] = $0 }
         /^tptp lane ueq-v25-28 / { for (i = 0; i < n; i++) print b[i]; exit }'
THVM_FOL_TRACE_GIVEN=1 timeout 30 "$solver" --ueq-lane=ueq-v25-28 --wall=2 "$inc" \
  > /dev/null 2> "$stage/alone.trace" || true
THVM_FOL_TRACE_GIVEN=1 timeout 30 "$solver" --wall=15 "$inc" > /dev/null 2> "$stage/inc.trace"
grep -q '^TPTP: equality resolution with deletion on 1 clause' "$stage/inc.trace"
grep -q '^tptp load erd_off=1' "$stage/inc.trace"
awk "$first40" "$stage/alone.trace" > "$stage/alone.tg"
awk "$first40" "$stage/inc.trace" > "$stage/inc.tg"
[ "$(wc -l < "$stage/alone.tg")" -eq 40 ]
cmp -s "$stage/alone.tg" "$stage/inc.tg"
echo 'Vampire-following unit equality lanes passed'
