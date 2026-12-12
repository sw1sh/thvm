#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-relation-carrier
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
grep -Fq 'THF relation carrier authenticated: 2 closed lambdas, 2 tag identities' "$stage/original.check"
grep -Fq 'THF AVATAR witness matched: f0_sk' "$stage/original.check"
grep -Fq 'THF native replay verified: 78 records' "$stage/original.check"

sed '/^fof(f1,/s/cP |/cP \&/' "$fixture/proof.p" >"$stage/wrong_lambda.p"
check wrong_lambda Unknown
grep -Fq 'THF relation helper refused: f1' "$stage/wrong_lambda.check"
sed '/^fof(f14,/s/tag_fn_i_o(X2) = tag_fn_i_o(Y5)/X2 = Y5/' \
    "$fixture/proof.p" >"$stage/raw_predicate_equality.p"
check raw_predicate_equality Unknown
grep -Fq 'THF relation helper refused: f14' "$stage/raw_predicate_equality.check"
sed '/^fof(f20,/s/lam1/lam2/g' "$fixture/proof.p" >"$stage/wrong_tag_value.p"
check wrong_tag_value Unknown
grep -Fq 'THF relation helper refused: f21' "$stage/wrong_tag_value.check"
sed '/^fof(f0,/s/tag_fn_i_o(Xx) = Xx/tag_fn_i_o(Xx) = R/' \
    "$fixture/proof.p" >"$stage/wrong_guard.p"
check wrong_guard Unknown
grep -Fq 'THF relation original binding refused: f0' "$stage/wrong_guard.check"
sed '/^fof(f0_sk,/s/sk0,sk1,sk2,sk3/sk0,sk1,sk2,sk3,app_fi_ox_o/' \
    "$fixture/proof.p" >"$stage/claimed_application.p"
check claimed_application Unknown
sed '/^cnf(sat_ref,/s/\[ssp0, .*\]/[ssp0]/' \
    "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown

printf '\nthf(tag_clash,type,tag_fn_i_o: ($i > $o) > $i > $o).\n' >>"$stage/input"
check original Unknown
sed 's/| ~ cP/\& ~ cP/' "$fixture/input" >"$stage/input"
check original Unknown

echo 'strict THF relation over predicate values: ok'
