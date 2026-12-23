#!/usr/bin/env bash
# Each higher-order encoding gets a brief attempt before the plain one takes
# its long phases. The attempts must not claim a model, and the search goes
# on in the plain encoding when they fail.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
data=$(cd "$(dirname "$0")" && pwd)/data/thf
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_TPTP_HOL=0 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_PROOFCHECK_WALL=10

solve() {
  cp "$data/$1.p" "$stage/input"
  timeout 20 "$solver" --proof --wall="$3" "$stage/input" > "$stage/out" 2> "$stage/log" || true
  grep -q "^% SZS status $2 " "$stage/out"
}
# Lanes run before the winner, and the encoding it ran in.
early() {
  awk -v comp="$1" -v max="$2" '
    /^tptp load thf_comp=/ { split($3, a, "[=,]"); at = a[2] }
    /^tptp lane .* r=[01]$/ { if (/r=1$/) won = 1; else if (!won) lanes++ }
    END { exit !(won && at == comp && lanes <= max) }' "$stage/log"
}

while read -r name comp; do
  solve "$name" Theorem 15
  early "$comp" 12
  timeout 15 "$checker" --check --szs "$stage/out" | grep -q '^% SZS status VerifiedGood '
done <<'CASES'
abs_induction 4
abs_closure 4
partial_app 4
ho_skolem 2
comp_k 1
CASES

# A proof in the plain encoding needs no other one.
solve apply_var Theorem 15
if grep -q '^tptp load thf_comp=' "$stage/log"; then exit 1; fi

solve abs_induction_false CounterSatisfiable 15
timeout 20 "$solver" --proof --wall=5 "$data/choice_empty.p" > "$stage/out" 2> "$stage/log" || true
if grep -Eq '^% SZS status (Theorem|Satisfiable|CounterSatisfiable) ' "$stage/out"; then exit 1; fi
awk '/^tptp load thf_comp=0,/ { back = 1; next } back && /^tptp lane vamp-n10w / { found = 1 }
     END { exit !found }' "$stage/log"
echo 'Higher-order opening checks passed'
