#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-reflexive-value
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
grep -Fq 'THF native replay verified: 6 records' "$stage/original.check"

sed 's/cA/fun_value/g; s/cEQ_THM/goal/g' "$fixture/input" >"$stage/input"
sed 's/cA/fun_value/g; s/cEQ_THM/goal/g' "$fixture/proof.p" >"$stage/renamed.p"
check renamed VerifiedGood

sed 's/cA: b > \$o/cA: b/' "$fixture/input" >"$stage/input"
check original Unknown
sed -e '/^thf(cEQ_THM,/i\
thf(other_type,type,other:b > $o).
' -e 's/cA = cA/cA = other/' "$fixture/input" >"$stage/input"
check original Unknown
cp "$fixture/input" "$stage/input"
sed 's/file('\''input'\'', cEQ_THM)/file('\''input'\'', invented)/' "$fixture/proof.p" >"$stage/source.p"
check source Unknown
sed '/^cnf(p4,/s/\[c0\]/[f0]/' "$fixture/proof.p" >"$stage/parent.p"
check parent Unknown
sed '/^cnf(c0,/s/cA != cA/cA = cA/' "$fixture/proof.p" >"$stage/polarity.p"
check polarity Unknown

echo 'strict THF reflexivity of a function value: ok'
