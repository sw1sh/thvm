#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-bool-value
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
grep -Fq 'THF original index records=279' "$stage/original.check"
grep -Fq 'THF Boolean value sources authenticated: 2 originals and a ground abbreviation' "$stage/original.check"
grep -Fq 'THF AVATAR final conflict checked: 12 clauses over 11 names' "$stage/original.check"
grep -Fq 'THF native replay verified: 57 records' "$stage/original.check"

sed '/^fof(f25,/s/lSue_THFTYPE_i/lMary_THFTYPE_i/' \
    "$fixture/proof.p" >"$stage/wrong_abbreviation.p"
check wrong_abbreviation Unknown
grep -Fq 'THF Boolean value abbreviation refused: f25' "$stage/wrong_abbreviation.check"
sed '/^fof(f26,/s/tt/ff/' "$fixture/proof.p" >"$stage/wrong_branch.p"
check wrong_branch Unknown
grep -Fq 'THF Boolean value source refused: f26' "$stage/wrong_branch.check"
sed '/^fof(f191,/s/n2009_THFTYPE_i/lBill_THFTYPE_i/' \
    "$fixture/proof.p" >"$stage/wrong_application.p"
check wrong_application Unknown
grep -Fq 'THF Boolean value source refused: f191' "$stage/wrong_application.check"
sed '/^fof(f26,/s/, ax26)/, ax25)/' "$fixture/proof.p" >"$stage/wrong_source.p"
check wrong_source Unknown
# Without sct0, setting spl0,3,10,12 true and the rest false satisfies the cited clauses.
sed '/^cnf(sat_ref,/s/, sct0,/,/' "$fixture/proof.p" >"$stage/missing_sct0.p"
check missing_sct0 Unknown
grep -Fq 'THF native replay refused: sat_ref ' "$stage/missing_sct0.check"

printf '\nthf(app_clash,type,app_o_o: ($o > $o) > $o > $o).\n' >>"$stage/input"
check original Unknown
sed '/^thf(ax26,axiom,/,/^$/s/lSue_THFTYPE_i/lMary_THFTYPE_i/' "$fixture/input" >"$stage/input"
check original Unknown
grep -Fq 'THF Boolean value abbreviation refused: f25' "$stage/original.check"

echo 'strict THF applied Boolean values: ok'
