#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-bool-tagged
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
grep -Fq 'THF tag helper shapes matched=3 claims=3' "$stage/original.check"
grep -Fq 'THF Boolean predicate arguments authenticated' "$stage/original.check"
test "$(grep -Fc 'THF demodulation matched both endpoints:' "$stage/original.check")" -eq 8
grep -Fq 'THF demodulation matched both endpoints: p956' "$stage/original.check"
grep -Fq 'THF Boolean CDCL clauses=53 names=34 result=0' "$stage/original.check"
grep -Fq 'THF AVATAR final conflict checked: 53 clauses over 34 names (CDCL)' "$stage/original.check"
grep -Fq 'THF native replay verified: 256 records' "$stage/original.check"

sed '/^fof(f0,/s/tag_nat(Xx) = tag_nat(Xy)/Xx = Xy/' \
    "$fixture/proof.p" >"$stage/raw_positive_equality.p"
check raw_positive_equality Unknown
grep -Fq 'THF included source binding refused: satz10' "$stage/raw_positive_equality.check"
sed '/^fof(f0,/s/orec3(tt,tt,ff)/orec3(tt,ff,tt)/' \
    "$fixture/proof.p" >"$stage/swapped_arguments.p"
check swapped_arguments Unknown
sed '/^fof(f6,/s/! \[X1\] : tag_nat(c1y(X1)) = c1y(X1)/tag_nat(x) = x/' \
    "$fixture/proof.p" >"$stage/wrong_tag_result_sort.p"
check wrong_tag_result_sort Unknown
grep -Fq 'THF tag helper refused: step=f6' "$stage/wrong_tag_result_sort.check"
sed '/^cnf(c0,/s/def0(X1,X1)/def0(X1,X2)/' "$fixture/proof.p" >"$stage/wrong_unifier.p"
check wrong_unifier Unknown
grep -Fq 'THF native replay refused: c0 ' "$stage/wrong_unifier.check"
sed '/^cnf(p956,/s/c2x(x)/c2x(y)/' "$fixture/proof.p" >"$stage/wrong_demod_endpoint.p"
check wrong_demod_endpoint Unknown
grep -Fq 'THF native replay refused: p956 ' "$stage/wrong_demod_endpoint.check"
sed '/^cnf(p956,/s/p956_f0, c33/p956_f0, c34/' "$fixture/proof.p" >"$stage/wrong_demod_unit.p"
check wrong_demod_unit Unknown
grep -Fq 'THF native replay refused: p956 ' "$stage/wrong_demod_unit.check"
sed '/^cnf(p956,/s/ | ~spl22//' "$fixture/proof.p" >"$stage/missing_demod_guard.p"
check missing_demod_guard Unknown
grep -Fq 'THF native replay refused: p956 ' "$stage/missing_demod_guard.check"
# With sct0 removed, spl1,3,5,8,10,12,15,18,23,24,26,29 true satisfies every cite.
sed '/^cnf(sat_ref,/s/, sct0,/,/' "$fixture/proof.p" >"$stage/missing_sct0.p"
check missing_sct0 Unknown
grep -Fq 'THF Boolean CDCL clauses=52 names=34 result=1' "$stage/missing_sct0.check"
grep -Fq 'THF native replay refused: sat_ref ' "$stage/missing_sct0.check"
sed '/^cnf(sat_ref,/s/\[ssp0, .*\]/[ssp0]/' "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown
grep -Fq 'THF native replay refused: sat_ref ' "$stage/missing_conflict.check"

sed '/^thf(satz10,axiom,/ { n; s/( less @ Xx @ Xy )/( less @ Xy @ Xx )/; }' \
    "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF included source binding refused: satz10' "$stage/original.check"

echo 'strict tagged THF Boolean predicate arguments: ok'
