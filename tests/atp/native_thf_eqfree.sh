#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixtures=$root/tests/atp/data/thf/native-eqfree
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

load() {
  cp "$fixtures/$1/input" "$stage/input"
  cp "$fixtures/$1/proof.p" "$stage/original.p"
}

load 'NUM728^1'
check original VerifiedGood
grep -Fq 'THF native replay verified: 15 records' "$stage/original.check"
sed '/^cnf(p4,/s/\[c1, p3\]/[c0, p3]/' "$stage/original.p" >"$stage/wrong_parent.p"
check wrong_parent Unknown
sed -i.bak '/^    fr:/s/nat > nat > frac/nat > frac > frac/' "$stage/input"
check original Unknown

load 'SYO081^5'
check original VerifiedGood
grep -Fq 'THF native replay verified: 7 records' "$stage/original.check"
sed '/^fof(f0,/s/? \[Y\]/! [Y]/' "$stage/original.p" >"$stage/wrong_quantifier.p"
check wrong_quantifier Unknown
sed '/^fof(f0,/s/cR(cB,Y)/cR(Y,cB)/' "$stage/original.p" >"$stage/wrong_binder.p"
check wrong_binder Unknown
sed '/^cnf(p2,/s/\[c1, c0\]/[c1, c1]/' "$stage/original.p" >"$stage/duplicate_parent.p"
check duplicate_parent Unknown
sed -i.bak '/^   =>/s/? \[Y:/! [Y:/' "$stage/input"
check original Unknown

echo 'strict equality-free first-order THF replay: ok'
