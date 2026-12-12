#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-set-predicate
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
grep -Fq 'THF predicate arguments authenticated' "$stage/original.check"
grep -Fq 'THF AVATAR witness matched: f0_sk' "$stage/original.check"
grep -Fq 'THF native replay verified: 13 records' "$stage/original.check"

sed '/^fof(f0,/s/tag_fn_i_o(Xphi2) = Xphi2/tag_fn_i_o(A1) = A1/' \
    "$fixture/proof.p" >"$stage/wrong_guard_binder.p"
check wrong_guard_binder Unknown
grep -Fq 'THF included source binding refused: nonemptyI' "$stage/wrong_guard_binder.check"
sed '/^fof(f0,/s/dsetconstr(A1,Xphi2)/dsetconstr(A1,A1)/' \
    "$fixture/proof.p" >"$stage/wrong_typed_argument.p"
check wrong_typed_argument Unknown
sed '/^fof(f0,/s/~ (in(Xx1,emptyset))/in(Xx1,emptyset)/' \
    "$fixture/proof.p" >"$stage/wrong_boolean_fold.p"
check wrong_boolean_fold Unknown
sed '/^fof(f0,/s/emptysetE, nonempty/nonempty, emptysetE/' \
    "$fixture/proof.p" >"$stage/wrong_definition_order.p"
check wrong_definition_order Unknown
sed '/^fof(f0_sk,/s/sk0,sk1,sk2/sk0,sk1,sk2,tag_fn_i_o/' \
    "$fixture/proof.p" >"$stage/claimed_projection.p"
check claimed_projection Unknown
sed '/^cnf(p24,/s/\[c3, p23\]/[c3, c4]/' \
    "$fixture/proof.p" >"$stage/wrong_closing_citation.p"
check wrong_closing_citation Unknown

printf '\nthf(tag_clash,type,tag_fn_i_o: ($i > $o) > $i > $o).\n' >>"$stage/input"
check original Unknown
sed 's/\[Xphi: \$o\] : Xphi/[Xphi: $o] : $true/' "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF included source binding refused: nonemptyI' "$stage/original.check"

sed 's/\[Xphi: \$o\] : Xphi/[Xphi: $o] : ($true \& Xphi)/' \
    "$fixture/input" >"$stage/input"
check original VerifiedGood
grep -Fq 'THF native replay verified: 13 records' "$stage/original.check"
sed 's/! \[Xphi: \$o\] : Xphi/? [Xphi: $o] : (Xphi \& ~ Xphi)/' \
    "$fixture/input" >"$stage/input"
check original VerifiedGood
sed 's/\[Xphi: \$o\] : Xphi/[Xphi: $o] : ((? [Xphi: $o] : (Xphi \& ~ Xphi)) | Xphi)/' \
    "$fixture/input" >"$stage/input"
check original VerifiedGood
sed 's/\[Xphi: \$o\] : Xphi/[Xphi: $o] : (? [Y: $o] : (Y | Xphi))/' \
    "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF included source binding refused: nonemptyI' "$stage/original.check"

echo 'strict THF guarded set predicate arguments: ok'
