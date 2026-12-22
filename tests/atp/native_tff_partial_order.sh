#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/partial-two-guards
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

for file in input proof.p; do
  sed -e 's/~ \$less(0,\$sum(-1,I)) | (~ \$less(0,I) | u(I,J,K) = \$sum(J,K))/u(I,J,K) = $product(I,$sum(J,K)) | (~ $less(0,$sum(-1,I)) | ~ $less(0,I))/' \
      -e 's/u(2,A,B) = \$sum(A,B)/$product(2,$sum(A,B)) = u(2,A,B)/' \
      -e 's/u(2,3,4) = \$sum(3,4)/$product(2,$sum(3,4)) = u(2,3,4)/g' \
      -e 's/u(2,3,4) != \$sum(3,4)/$product(2,$sum(3,4)) != u(2,3,4)/' \
      "$fixture/$file" >"$stage/$file"
done

check() {
  local name=$1 status=$2 detail=$3
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log" ||
     ! grep -Fq "$detail" "$stage/$name.log"; then
    cat "$stage/$name.log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 mutation=$3 rule=${4:-theory_instantiation}
  sed "/^tff($step,/$mutation" "$stage/proof.p" >"$stage/$name.p"
  if cmp -s "$stage/proof.p" "$stage/$name.p"; then
    return 1
  fi
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}

check proof VerifiedGood 'step=partial rule=theory_instantiation verdict=VALID'
grep -Fq 'step=close rule=resolution verdict=VALID' "$stage/proof.log"
reject negative_equation partial 's/ = u/ != u/'
reject dropped_guard two 's/ | ~ \$less(0,I)//' file
reject changed_witness partial 's/u(2,A,B)/u(3,A,B)/'
reject false_guard partial 's/product(2,/product(1,/;s/u(2,A,B)/u(1,A,B)/'
reject collapsed_binders partial 's/u(2,A,B)/u(2,A,A)/'
reject wrong_theory partial 's/theory(arithmetic)/theory(other)/'

sed 's/~ \$less(0,I)/$less(0,I)/' "$stage/input" >"$stage/true_guard.input"
mv "$stage/true_guard.input" "$stage/input"
sed '/^tff(two,/s/~ \$less(0,I)/$less(0,I)/' "$stage/proof.p" >"$stage/true_guard.p"
check true_guard Unknown 'step=partial rule=theory_instantiation verdict=UNKNOWN'

echo 'native typed equation-first theory instantiation: ok'
