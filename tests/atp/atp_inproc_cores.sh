#!/usr/bin/env bash
# tptp_inproc --cores=N runs a pure unit equality problem's portfolio on N
# worker processes, as Vampire's portfolio mode runs its schedule:
#   a forked slice proves COL006-5 on four cores while half the workers run
#     Vampire's champions;
#   with --share the slices exchange lemmas, and the proof, with any logged steps of
#     the lemmas it cites, passes the proof checker;
#   --cores=1 runs the portfolio in this process, with no slice forked;
#   first-order input (LCL895+1) is solved in this process, as without --cores.
#
# Usage: tests/atp/atp_inproc_cores.sh [bin/tptp_inproc] [bin/FindProof]
set -Eeuo pipefail
trap 'echo "failed at line $LINENO: $BASH_COMMAND" >&2' ERR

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
test "$(grep -c '^tptp load [0-9]' "$stage/four.trace")" = 1

# This one shares lemmas and is proved on any number of processors. On COL006-5 the order in
# which the workers run decides whether a lemma arrives, and a lemma can cost it the proof.
timeout 30 "$solver" --cores=4 --share --wall=15 --proof "$data/ueq/COL042-10.p" > "$stage/share.out" 2> "$stage/share.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/share.out"
grep -Eq '^cores shared [1-9][0-9]* lemmas' "$stage/share.trace"
# LibraryLink reads problem text, so its file citations use the name input.
cp "$data/ueq/COL042-10.p" "$stage/input"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=60 \
  timeout 90 "$checker" --check --szs "$stage/share.out" | grep -q 'SZS status VerifiedGood'

timeout 30 "$solver" --cores=1 --wall=15 "$data/ueq/COL006-5.p" > "$stage/one.out" 2> "$stage/one.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/one.out"
test "$(grep -c '^cores slice ' "$stage/one.trace")" = 0

timeout 30 "$solver" --cores=4 --wall=15 "$data/fof/LCL895+1.p" > "$stage/fof.out" 2> "$stage/fof.trace"
grep -q '^% SZS status Theorem ' "$stage/fof.out"
test "$(grep -c '^cores slice ' "$stage/fof.trace")" = 0

echo "multi-core unit equality portfolio passed"
