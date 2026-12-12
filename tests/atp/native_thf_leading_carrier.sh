#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-leading-carrier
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
grep -Fq 'THF leading predicate claims checked: f0 (2 symbols)' "$stage/original.check"
grep -Fq 'THF AVATAR witness matched: f0_sk' "$stage/original.check"
grep -Fq 'THF Boolean CDCL clauses=31 names=29 result=0' "$stage/original.check"
grep -Fq 'THF native replay verified: 171 records' "$stage/original.check"

sed 's/thf_csk_1/fresh_left/g; s/thf_csk_2/fresh_right/g' \
    "$fixture/proof.p" >"$stage/renamed.p"
check renamed VerifiedGood
sed 's/thf_csk_1/app_a_o/g' "$fixture/proof.p" >"$stage/claimed_application.p"
check claimed_application Unknown
grep -Fq 'THF leading predicate name refused: app_a_o' "$stage/claimed_application.check"
sed '/^fof(f0,/s/thf_csk_1, thf_csk_2/thf_csk_2, thf_csk_1/' \
    "$fixture/proof.p" >"$stage/wrong_leading_order.p"
check wrong_leading_order Unknown
sed '/^fof(f0,/s/tag_fn_a_o(Xq1) = Xq1/tag_fn_a_o(Xx) = Xx/' \
    "$fixture/proof.p" >"$stage/wrong_guard.p"
check wrong_guard Unknown
grep -Fq 'THF included source binding refused: cTHM251C_pme' "$stage/wrong_guard.check"
sed '/^fof(sdef0,/s/\[avatar_definition\]/[unauthenticated]/' \
    "$fixture/proof.p" >"$stage/unverified_definition.p"
check unverified_definition Unknown
sed '/^cnf(p100,/s/sk3(X0)/sk2(X0)/' \
    "$fixture/proof.p" >"$stage/wrong_factor.p"
check wrong_factor Unknown
grep -Fq 'THF native replay refused: p100 ' "$stage/wrong_factor.check"
sed '/^cnf(p125,/s/def4(sk17)/def2(sk17)/' \
    "$fixture/proof.p" >"$stage/wrong_wide_resolvent.p"
check wrong_wide_resolvent Unknown
grep -Fq 'THF native replay refused: p125 ' "$stage/wrong_wide_resolvent.check"
sed '/^cnf(p125,/s/def4(sk17)/def4(sk17) | def4(sk17)/' \
    "$fixture/proof.p" >"$stage/beyond_width_bound.p"
check beyond_width_bound Unknown
grep -Fq 'THF native replay refused: p125 ' "$stage/beyond_width_bound.check"
# Omitting sct0 admits spl1,3,4,7,9,12,15,18,21,33 true and the rest false.
sed '/^cnf(sat_ref,/s/, sct0,/,/' "$fixture/proof.p" >"$stage/missing_sct0.p"
check missing_sct0 Unknown
grep -Fq 'THF Boolean CDCL clauses=30 names=29 result=1' "$stage/missing_sct0.check"
grep -Fq 'THF native replay refused: sat_ref ' "$stage/missing_sct0.check"
sed '/^cnf(sat_ref,/s/\[ssp0, .*\]/[ssp0]/' \
    "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown

printf '\nthf(tag_clash,type,tag_fn_a_o: (a > $o) > a > $o).\n' >>"$stage/input"
check original Unknown

echo 'strict THF guarded leading predicate carrier: ok'
