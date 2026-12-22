#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/cut-branch
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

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
  sed "/^tff(tv13,/$2" "$fixture/proof.p" >"$stage/$1.p"
  if cmp -s "$stage/$1.p" "$fixture/proof.p"; then
    return 1
  fi
  check "$1" Unknown 'step=tv13 rule=theory_normalization verdict=UNKNOWN'
}

cp "$fixture/"{input,proof.p} "$stage"
check proof VerifiedGood 'step=tv13 rule=theory_normalization verdict=VALID'
grep -Fq 'step=tv4 rule=arithmetic_lemma verdict=VALID' "$stage/proof.log"
grep -Fq 'step=tv7 rule=arithmetic_lemma verdict=VALID' "$stage/proof.log"
grep -Fq 'step=tv24 rule=resolution verdict=VALID' "$stage/proof.log"

sed '/^tff(tv4,/s/h1:1/h1:-1/' "$fixture/proof.p" > "$stage/positive.p"
check positive Unknown 'step=tv4 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv7,/s/h3:-1/h3:1/' "$fixture/proof.p" > "$stage/negative.p"
check negative Unknown 'step=tv7 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv12,/s/bind(Y, 2)/bind(Y, 3)/' "$fixture/proof.p" > "$stage/instance.p"
check instance Unknown 'step=tv12 rule=instantiation verdict=UNKNOWN'

reject wrong_shift 's/less(f(k), 1)/less(f(k), 2)/'
reject wrong_argument 's/power(2, f(k))/power(3, f(k))/'
reject wrong_coefficient 's/product(2, power/product(3, power/'
reject reversed_comparison 's/less(f(k), 1)/less(1, f(k))/'
reject flipped_sign 's/| \$less(f(k), 1)/| ~ $less(f(k), 1)/'
reject dropped_literal 's/ | \$less(f(k), 1)//'
reject wrong_parent 's/\[tv12\]/[tv11]/'
reject cited_twice 's/\[tv12\]/[tv12, tv12]/'

printf '%s\n' "tff(quoted_type,type,'f(k)':\$int)." >>"$stage/input"
reject quoted_collision "s/power(2, f(k))/power(2, 'f(k)')/"

echo 'native typed cut branch: ok'
