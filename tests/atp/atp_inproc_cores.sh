#!/usr/bin/env bash
# tptp_inproc --cores=N runs a pure unit equality problem's portfolio on N
# worker processes, as Vampire's portfolio mode runs its schedule:
#   COL006-5, which one core proves only in ueq-v25-28 near 6 s, is proved on
#     four cores with its proof, by a forked slice, while half the workers run
#     Vampire's champions;
#   with --share the slices exchange lemmas, and the proof, with any logged steps of
#     the lemmas it cites, passes the proof checker;
#   --cores=1 runs the portfolio in this process, with no slice forked;
#   first-order input (LCL895+1) is solved in this process, as without --cores.
#
# Usage: tests/atp/atp_inproc_cores.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
data=$root/tests/atp/data
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1

timeout 30 "$solver" --cores=4 --wall=15 --proof "$data/ueq/COL006-5.p" > "$stage/four.out" 2> "$stage/four.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/four.out"
grep -q '^% SZS output start Proof ' "$stage/four.out"
[ "$(grep -c '^% SZS status ' "$stage/four.out")" -eq 1 ]
grep -Eq '^cores slice ueq-champ-[a-z]+ +0\.[0-9]+ limit ' "$stage/four.trace"
grep -Eq '^cores slice [a-z0-9-]+ +[0-9.]+ exit 0$' "$stage/four.trace"

timeout 30 "$solver" --cores=4 --share --wall=15 --proof "$data/ueq/COL006-5.p" > "$stage/share.out" 2> "$stage/share.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/share.out"
grep -Eq '^cores shared [1-9][0-9]* lemmas' "$stage/share.trace"
THVM_PROOFCHECK_WALL=60 timeout 90 "$checker" --check --szs "$stage/share.out" | grep -q 'SZS status VerifiedGood'

timeout 30 "$solver" --cores=1 --wall=15 "$data/ueq/COL006-5.p" > "$stage/one.out" 2> "$stage/one.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/one.out"
! grep -q '^cores slice ' "$stage/one.trace"

timeout 30 "$solver" --cores=4 --wall=15 "$data/fof/LCL895+1.p" > "$stage/fof.out" 2> "$stage/fof.trace"
grep -q '^% SZS status Theorem ' "$stage/fof.out"
! grep -q '^cores slice ' "$stage/fof.trace"

echo "multi-core unit equality portfolio passed"
