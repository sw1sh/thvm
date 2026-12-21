#!/usr/bin/env bash
# Single-core FindProof and THVMLink share the UEQ portfolio. File input
# keeps the source path, so the checker can replay an exported proof.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=30

problem=$root/tests/atp/data/ueq/PUZ164-1.p
timeout 25 "$solver" --schedule --szs --proof --wall=15 "$problem" > "$stage/proof" 2> "$stage/trace"
grep -q '^tptp lane ueq-v25-39 .* r=1$' "$stage/trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/proof"
test "$(grep -c '^% SZS output start ' "$stage/proof")" = 1
test "$(grep -c '^% SZS output end ' "$stage/proof")" = 1
grep -Fq "file('$problem'," "$stage/proof"
timeout 40 "$solver" --check --szs "$stage/proof" | grep -q '^% SZS status VerifiedGood '

echo 'cnf(ax,axiom,f(X) = X).' > "$stage/a.ax"
cat > "$stage/inc.p" <<'EOF'
include('a.ax').
cnf(goal,negated_conjecture,f(a) != a).
EOF
timeout 15 "$solver" --schedule --szs --wall=5 "$stage/inc.p" > "$stage/status" 2> "$stage/inc.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/status"
test "$(wc -l < "$stage/status")" -eq 1
timeout 15 "$solver" --schedule --szs --proof --wall=5 "$stage/inc.p" > "$stage/inc.tstp" 2> "$stage/inc.proof.trace"
timeout 40 "$solver" --check --szs "$stage/inc.tstp" | grep -q '^% SZS status VerifiedGood '

echo 'cnf(ne,axiom,a != b).' > "$stage/sat.p"
timeout 15 "$solver" --schedule --szs --proof --wall=5 "$stage/sat.p" > "$stage/model" 2> "$stage/sat.trace"
grep -q '^% SZS status Satisfiable ' "$stage/model"
grep -q '^% SZS output start FiniteModel ' "$stage/model"
grep -q '^% SZS output end FiniteModel ' "$stage/model"
test "$(grep -c '^% SZS status ' "$stage/model")" = 1

mkdir "$stage/errors"
THVM_ATP_SCHED_ERRDIR="$stage/errors" timeout 15 "$solver" --schedule --szs --wall=5 "$stage/inc.p" \
  > "$stage/legacy" 2> "$stage/legacy.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/legacy"
test -f "$stage/errors/twee-raw.err"

timeout 15 "$solver" --lane=wm --szs --wall=5 "$stage/inc.p" > "$stage/single" 2> "$stage/wm.trace"
grep -q '^% SZS status Unsatisfiable ' "$stage/single"
grep -q '^% FindProof schedule winner: wm$' "$stage/wm.trace"
echo 'Single-core UEQ schedule and proof replay passed'
