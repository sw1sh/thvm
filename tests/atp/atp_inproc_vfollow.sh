#!/usr/bin/env bash
# Vampire's winning strategies, each under its following lane (vstrat.py
# follow), prove problems whose order of search the lane now follows:
#   GRP177-1: goal guessing (gtg=exists_sym) keeps the guessed hypotheses
#     goals, so the Twee transformation names their subterms as Vampire's
#     does (fof_hyp_marks); Vampire activates 187 clauses;
#   LAT076-1: the following lane runs Vampire's AVATAR (vavatar), under
#     which Discount sends a selected clause that forward demodulation
#     rewrites back to passive (cnf_vgen_select); Vampire activates 381.
# Both timed out before.
#
# Usage: tests/atp/atp_inproc_vfollow.sh [solver]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
data=$root/tests/atp/data/ueq
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_ATP_SCHED_MAX_PAR=1

while read -r prob limit strategy; do
  lane=$(uv run --offline --no-project python -B "$root/tools/casc/vstrat.py" follow "$strategy")
  THVM_TPTP_LANE="$lane" timeout 30 "$solver" --wall=10 "$data/$prob.p" \
    > "$stage/$prob.out" 2> "$stage/$prob.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$prob.out"
  given=$(grep -c '^\[TG\] active:' "$stage/$prob.trace")
  [ "$given" -le "$limit" ]
done <<'P'
GRP177-1 400 lrs+10_3:4_to=lpo:sil=256000:tgt=ground:sp=reverse_frequency:sos=on:fd=preordered:i=379:gtgl=3:bd=preordered:gtg=exists_sym
LAT076-1 1000 dis+10_1024_slsqr=8,1:sil=32000:tgt=ground:prc=on:sp=unary_first:spb=non_intro:slsqc=2:slsq=on:i=1182:kws=inv_precedence:slsql=off:bs=on
P
echo 'Vampire-following lanes: ok'
