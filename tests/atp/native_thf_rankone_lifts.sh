#!/usr/bin/env bash
set -euo pipefail

checker=$1
fixtures=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 15 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check" || { cat "$stage/$1.check"; exit 1; }
}

cp "$fixtures/DAT133^1/input" "$stage/input"
cp "$fixtures/DAT133^1/proof.p" "$stage/dat.p"
check dat VerifiedGood
grep -Fq 'TH1 erased sources authenticated: 3 originals, 1 concrete instance' "$stage/dat.check"
grep -Fq 'THF native replay verified: 14 records' "$stage/dat.check"
sed '/^fof(f0,/s/lam2/lam3/' "$stage/dat.p" >"$stage/wrong_lift.p"
check wrong_lift Unknown
grep -Fq 'TH1 erased source refused: f0' "$stage/wrong_lift.check"

cp "$fixtures/ITP052^2/input" "$stage/input"
cp "$fixtures/ITP052^2/proof.p" "$stage/itp.p"
check itp VerifiedGood
grep -Fq 'TH1 erased sources authenticated: 5 originals, 1 concrete instance' "$stage/itp.check"
grep -Fq 'THF native replay verified: 23 records' "$stage/itp.check"
sed '/^fof(f5,/s/<=>/=>/' "$stage/itp.p" >"$stage/wrong_boolean_equality.p"
check wrong_boolean_equality Unknown
grep -Fq 'TH1 erased source refused: f5' "$stage/wrong_boolean_equality.check"
sed '/^fof(f68,/s/conj_0/tfree_0/' "$stage/itp.p" >"$stage/wrong_hypothesis.p"
check wrong_hypothesis Unknown
grep -Fq 'TH1 erased source refused: f68' "$stage/wrong_hypothesis.check"

echo 'strict TH1 larger originals and lifted sources: ok'
