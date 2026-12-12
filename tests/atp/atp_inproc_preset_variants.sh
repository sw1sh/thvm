#!/usr/bin/env bash
# The same preset can have independent simplification and goal experiments.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cat > "$stage/input" <<'PROBLEM'
fof(ax1,axiom,![X]:(p(X) => q(X))).
fof(ax2,axiom,![X]:(q(X) => r(X))).
fof(ax3,axiom,![X]:(t(X) | ~t(f(X)))).
fof(side,hypothesis,isolated(k)).
fof(goal,conjecture,p(c) => r(c)).
PROBLEM
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=320
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8
count=0
while IFS=$'\t' read -r group preset lane; do
  if [[ $group == group ]]; then continue; fi
  [[ $lane == cfg:* ]]
  THVM_TPTP_LANE="$lane" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/out" 2> "$stage/trace"
  grep -q '^tptp lane cfg .* steps .* r=1$' "$stage/trace"
  grep -q '^% SZS status Theorem ' "$stage/out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/out" > "$stage/proof"
  timeout 14 "$checker" --check --szs "$stage/proof" > "$stage/check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$stage/check"
  echo "$group $preset VerifiedGood"
  count=$((count + 1))
done < "$root/tools/casc/vampire_preset_variants.tsv"
test "$count" = 12
