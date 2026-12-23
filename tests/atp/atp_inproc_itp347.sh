#!/usr/bin/env bash
# Strict replay of a saved ITP347_1 proof: tagged sorts, input equality
# resolution and an AVATAR conflict over 12 clauses. atp_inproc_tag_weight.sh
# searches the same input.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
fixture=$root/tests/atp/data/tfa/native_replay/itp347
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
timeout 14 "$checker" --check --szs "$stage/target.proof" > "$stage/target.check" 2>&1
grep -Fq 'erased TFF verified: 156 records' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 12 clauses over 11 names' "$stage/target.check"
grep -Fxq '% SZS status VerifiedGood for target.proof' "$stage/target.check"
