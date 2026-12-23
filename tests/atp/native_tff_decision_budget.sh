#!/usr/bin/env bash
# The arithmetic decision (tools/atp_cli/tff_valid.c) keeps to its budget.
# ARI698_1 has eleven linear equations with coefficients of 1000. At a wall of
# 5 s the decision fails on it, and its elimination used to run on past the
# time and the memory it may use, which ended the run with ResourceOut.
#
# Usage: tests/atp/native_tff_decision_budget.sh [bin/FindProof] [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cp "$root/tests/atp/data/tfa/ARI698_1.p" "$d/input"
(ulimit -v 6291456; timeout 9 "$prover" --proof --wall=5 "$d/input") > "$d/out" 2>/dev/null || true
grep -q '^% SZS status Theorem ' "$d/out" || { grep -m1 SZS "$d/out"; exit 1; }
verdict=$(THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_STRICT=1 timeout 13 \
  "$checker" --check --szs "$d/out" 2>/dev/null | grep -o 'Verified[A-Za-z]*\|Unknown' || true)
[[ $verdict == VerifiedGood ]] || { echo "proof: ${verdict:-no verdict}"; exit 1; }
echo 'native_tff_decision_budget: ok'
