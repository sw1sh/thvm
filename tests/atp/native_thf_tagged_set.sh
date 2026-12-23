#!/usr/bin/env bash
set -euo pipefail

checker=$1
fixture=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/SEU515^1}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.check" || { cat "$stage/$1.check"; exit 1; }
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood
grep -Fq 'THF tagged set source authenticated' "$stage/original.check"
grep -Fq 'THF native replay verified: 15 records' "$stage/original.check"

sed '/^fof(f0,/s/tag_i(Xx42) = Xx42/tag_i(Xx42) = emptyset/' \
    "$fixture/proof.p" >"$stage/wrong_universal_guard.p"
check wrong_universal_guard 'Unknown|VerifiedBad'
grep -Fq 'THF included source binding refused: setadjoinE' "$stage/wrong_universal_guard.check"
sed '/^fof(f0,/s/tag_i(B2) = B2/tag_i(B2) = A3/' \
    "$fixture/proof.p" >"$stage/wrong_existential_guard.p"
check wrong_existential_guard 'Unknown|VerifiedBad'
sed '/^fof(f0,/s/lam1(ff)/lam1(emptyset)/' \
    "$fixture/proof.p" >"$stage/wrong_false_predicate.p"
check wrong_false_predicate 'Unknown|VerifiedBad'
sed '/^fof(f0,/s/app_i_i_o(Xphi,Xx8)/app_i_i_o(Xphi,A5)/' \
    "$fixture/proof.p" >"$stage/wrong_partial_application.p"
check wrong_partial_application 'Unknown|VerifiedBad'
sed '/^cnf(c99,/s/sk26 != sk24/sk26 != sk25/' "$fixture/proof.p" > "$stage/other_term.p"
check other_term 'Unknown|VerifiedBad'
sed '/^cnf(c99,/s/sk26 != sk24/sk26 = sk24/' "$fixture/proof.p" > "$stage/same_sign.p"
check same_sign 'Unknown|VerifiedBad'
sed '/^cnf(p2039,/s/\[c99, p2038\]/[c95, p2038]/' "$fixture/proof.p" > "$stage/wrong_pivot.p"
check wrong_pivot 'Unknown|VerifiedBad'
sed '/^cnf(p2040,/s/\[c100, p2039\]/[c100, c99]/' \
    "$fixture/proof.p" >"$stage/wrong_closing_citation.p"
check wrong_closing_citation 'Unknown|VerifiedBad'

echo 'strict tagged set source and refutation: ok'
