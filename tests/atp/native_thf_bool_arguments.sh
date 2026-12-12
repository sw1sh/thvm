#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-bool-arguments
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
grep -Fq 'THF Boolean predicate arguments authenticated' "$stage/original.check"
grep -Fq 'THF native replay verified: 41 records' "$stage/original.check"

sed '/^fof(f0,/s/cP(tt)/cP(ff)/' "$fixture/proof.p" >"$stage/wrong_branch_value.p"
check wrong_branch_value Unknown
grep -Fq 'THF included source binding refused: cTRIVEXT1' "$stage/wrong_branch_value.check"
sed '/^fof(f0,/s/~ (a)/~ (b)/' "$fixture/proof.p" >"$stage/wrong_branch_guard.p"
check wrong_branch_guard Unknown
sed '/^fof(f0,/s/ | (~ (a) \& cP(ff))//' "$fixture/proof.p" >"$stage/missing_branch.p"
check missing_branch Unknown
sed '/^fof(sdef5,/s/\[spl5\]/[tt]/' "$fixture/proof.p" >"$stage/value_claim.p"
check value_claim Unknown
sed '/^cnf(sat_ref,/s/, sct0//' "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown

printf '\nthf(tt_clash,type,tt: $i).\n' >>"$stage/input"
check original Unknown
sed 's/<=> b/=> b/' "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF included source binding refused: cTRIVEXT1' "$stage/original.check"

echo 'strict THF Boolean predicate arguments: ok'
