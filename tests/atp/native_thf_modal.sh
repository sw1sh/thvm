#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-modal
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
grep -Fq 'THF native replay verified: 14 records' "$stage/original.check"

sed 's/Phi/PhiRenamed/g; s/Psi/PsiRenamed/g' "$fixture/Axioms/LCL013^0.ax" >"$stage/Axioms/LCL013^0.ax"
check original VerifiedGood
awk '/^thf\(/ {serial = $0 ~ /^thf\(mserial,/}
     {if (serial) sub(/R @ S @ T/, "R @ T @ S"); print}' \
    "$fixture/Axioms/LCL013^0.ax" >"$stage/Axioms/LCL013^0.ax"
check original Unknown
cp "$fixture/Axioms/LCL013^0.ax" "$stage/Axioms/LCL013^0.ax"

sed 's/definition_unfolding(\[mserial\])/definition_unfolding([mserial, mserial])/' \
    "$fixture/proof.p" >"$stage/duplicate_definition.p"
check duplicate_definition Unknown
sed 's/definition_unfolding(\[mvalid, mimplies,/definition_unfolding([mimplies, mvalid,/' \
    "$fixture/proof.p" >"$stage/definition_order.p"
check definition_order Unknown
sed '/^fof(f1,/s/rel_d(W,V1)/rel_d(V1,V1)/' "$fixture/proof.p" >"$stage/capture.p"
check capture Unknown
sed '/^cnf(p6,/s/\[c0, p5\]/[c1, p5]/' "$fixture/proof.p" >"$stage/wrong_parent.p"
check wrong_parent Unknown
sed "/LCL013\^2\.ax/s/')./', [a1])./" "$fixture/input" >"$stage/input"
check original Unknown
cp "$fixture/input" "$stage/input"
{
  printf "include('Axioms/LCL013^0.ax').\n"
  cat "$fixture/Axioms/LCL013^2.ax"
} >"$stage/Axioms/LCL013^2.ax"
check original Unknown
mkdir "$stage/library"
cp -R "$fixture/Axioms" "$stage/library/Axioms"
{
  cat "$fixture/Axioms/LCL013^2.ax"
  awk 'BEGIN { for (i = 0; i < 17000; i++) printf "x"; print "" }' | sed 's/^/% /'
} >"$stage/Axioms/LCL013^2.ax"
TPTP="$stage/library" check original Unknown

echo 'strict THF modal include and definition replay: ok'
