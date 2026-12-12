#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-modal-split
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
cp -R "$root/tests/atp/data/thf/native-modal/Axioms" "$stage/Axioms"
check original VerifiedGood
grep -Fq 'THF named CNF parent=f1_sk name=def0 arity=0 clauses=6' "$stage/original.check"
grep -Fq 'THF native replay verified: 45 records' "$stage/original.check"

sed '/^cnf(c3,/s/def0 |/~def0 |/' "$fixture/proof.p" >"$stage/changed_clause.p"
check changed_clause Unknown
sed '/^cnf(c6,/s/\[f1_sk\]/[c1]/' "$fixture/proof.p" >"$stage/wrong_source.p"
check wrong_source Unknown
awk '/^cnf\(c3,/ {print; sub(/c3,/, "c9,")} {print}' \
    "$fixture/proof.p" >"$stage/duplicate_claim.p"
check duplicate_claim Unknown
sed '/^cnf(p13,/s/\[p11, p4\]/[p4, p4]/' "$fixture/proof.p" >"$stage/wrong_resolution.p"
check wrong_resolution Unknown
sed '/^cnf(sat_ref,/s/sct0, //' "$fixture/proof.p" >"$stage/missing_conflict.p"
check missing_conflict Unknown
sed '/^thf(prove,/i\
thf(clash,type,def0:$o).
' "$fixture/input" >"$stage/input"
check original Unknown

echo 'strict THF modal named CNF and AVATAR replay: ok'
