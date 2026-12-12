#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-modal-app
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
grep -Fq 'THF abstraction checked: f35' "$stage/original.check"
grep -Fq 'THF native replay verified: 37 records' "$stage/original.check"

sed 's/abs30/fresh_predicate_value/g' "$fixture/proof.p" >"$stage/renamed.p"
check renamed VerifiedGood

sed '/^fof(f35,/s/reli(Y19,Y20)/reli(Y20,Y19)/' \
    "$fixture/proof.p" >"$stage/wrong_body.p"
check wrong_body Unknown
grep -Fq 'THF abstraction refused: f35' "$stage/wrong_body.check"
sed '/^fof(f35,/s/\[X1\]/[Y19]/; /^fof(f35,/s/thf_csk_1(X1,Y20)/thf_csk_1(Y19,Y20)/' \
    "$fixture/proof.p" >"$stage/captured_parameter.p"
check captured_parameter Unknown
sed '/^fof(f35,/s/, \[new_symbols(definition, \[abs30\])\]//' \
    "$fixture/proof.p" >"$stage/missing_owner.p"
check missing_owner Unknown
sed '/^fof(f4_sk,/s/sk4,sk5/sk4,sk5,abs30/' "$fixture/proof.p" >"$stage/duplicate_owner.p"
check duplicate_owner Unknown
sed '/^fof(f4_sk,/s/sk4,sk5/sk4,sk5,app_i_o/' "$fixture/proof.p" >"$stage/projection_owner.p"
check projection_owner Unknown
sed '/^fof(f4,/s/app_i_o(A4,Y9)/app_i_o(Y9,A4)/' "$fixture/proof.p" >"$stage/wrong_application.p"
check wrong_application Unknown
grep -Fq 'THF included source binding refused: ax_i_r_commute' "$stage/wrong_application.check"
sed '/^cnf(p11415,/s/\[p11369, c17\]/[p11369, c16]/' "$fixture/proof.p" >"$stage/wrong_closure.p"
check wrong_closure Unknown

cp "$fixture/input" "$stage/input"
printf '\nthf(abs_clash,type,abs30: $i > $o).\n' >>"$stage/input"
check original Unknown
cp "$fixture/input" "$stage/input"
printf '\nthf(app_clash,type,app_i_o: ($i > $o) > $i > $o).\n' >>"$stage/input"
check original Unknown
cp "$fixture/input" "$stage/input"
sed '/^thf(ax_i_r_commute,axiom,/ { n; s/mbox @ relr @ A/mbox @ reli @ A/; }' \
    "$fixture/Axioms/LCL009^0.ax" >"$stage/Axioms/LCL009^0.ax"
check original Unknown

echo 'strict THF application and abstraction replay: ok'
