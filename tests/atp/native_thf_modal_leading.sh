#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-modal-leading
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
cp -R "$fixture/Axioms" "$stage/Axioms"
check original VerifiedGood
grep -Fq 'THF leading predicate claims checked: f0 (3 symbols)' "$stage/original.check"
grep -Fq 'THF native replay verified: 11 records' "$stage/original.check"

sed 's/thf_csk_1/fresh_relation/g; s/thf_csk_2/fresh_left/g; s/thf_csk_3/fresh_right/g' \
    "$fixture/proof.p" >"$stage/renamed.p"
check renamed VerifiedGood
sed '/^fof(f0,/s/thf_csk_2, thf_csk_3/thf_csk_3, thf_csk_2/' \
    "$fixture/proof.p" >"$stage/wrong_order.p"
check wrong_order Unknown
sed '/^fof(f0,/s/, thf_csk_3])])/])])/' "$fixture/proof.p" >"$stage/missing_claim.p"
check missing_claim Unknown
sed '/^fof(f0,/s/thf_csk_1(W,Y)/thf_csk_1(W)/' "$fixture/proof.p" >"$stage/wrong_arity.p"
check wrong_arity Unknown
awk '{print} /^fof\(f0,/ {print "fof(early, plain, thf_csk_1(sk0,sk1), inference(nnf_transformation, [status(thm)], [f0]))."}' \
    "$fixture/proof.p" >"$stage/outside_negation.p"
check outside_negation Unknown
grep -Fq 'THF leading predicate scope refused: early' "$stage/outside_negation.check"
sed '/^thf(thm,/i\
thf(clash,type,thf_csk_1:$i > $i > $o).
' "$fixture/input" >"$stage/input"
check original Unknown

echo 'strict THF leading predicate claims: ok'
