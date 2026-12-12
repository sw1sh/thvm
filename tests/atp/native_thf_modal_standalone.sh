#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-modal-standalone
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood
grep -Fq 'THF standalone expanded source authenticated' "$stage/original.check"
grep -Fq 'THF native replay verified: 83 records' "$stage/original.check"

sed '/^fof(f5,/s/mimplies_def, mand_def/mand_def, mimplies_def/' \
    "$fixture/proof.p" >"$stage/wrong_definition_order.p"
check wrong_definition_order Unknown
grep -Fq 'THF included source citations refused: axiom_charge_u' "$stage/wrong_definition_order.check"
sed '/^fof(f0,/s/mrel_#c_reflexive/mrel_#u_reflexive/' \
    "$fixture/proof.p" >"$stage/wrong_axiom.p"
check wrong_axiom Unknown
grep -Fq 'THF included source binding refused: mrel_#u_reflexive' "$stage/wrong_axiom.check"
sed '/^cnf(sat_ref,/s/, sct3//' "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown
sed '/^thf(mimplies_def,definition,/,/^$/s/=>/\&/' "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF included source binding refused: requirement_1' "$stage/original.check"

echo 'strict standalone modal THF replay: ok'
