#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/equality-sum
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2 detail=$3
  timeout 12 "$checker" --check --szs "$stage/proof.p" >"$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for proof.p" "$stage/$name.log" ||
     ! grep -Fq "$detail" "$stage/$name.log"; then
    cat "$stage/$name.log" >&2
    return 1
  fi
  printf '%s %s\n' "$name" "$status"
}
reject() {
  sed "$2" "$fixture/proof.p" >"$stage/proof.p"
  if cmp -s "$fixture/proof.p" "$stage/proof.p"; then
    return 1
  fi
  check "$1" Unknown "${3:-step=p1762 rule=arithmetic_tautology verdict=UNKNOWN}"
}

cp "$fixture/"{input,proof.p} "$stage"
check additive_equality VerifiedGood 'step=p1762 rule=arithmetic_tautology verdict=VALID'
grep -Fq 'step=close rule=resolution verdict=VALID' "$stage/additive_equality.log"
reject wrong_endpoint '/^tff(p1762,/s/ = sk12,/ = $sum(sk12,1),/'
reject changed_sign '/^tff(p1762,/s/\$uminus(sk15)/sk15/'
reject changed_application '/^tff(p1762,/s/sk19(sk22)/sk20(sk22)/'
reject missing_equation '/^tff(p1762,/s/size1(sk19(sk22)) != sk15 | //'
reject multiple_conclusions '/^tff(p1762,/s/ != sk15/ = sk15/'
reject nonlinear '/^tff(p1762,/s/sk15/$product(sk15,sk15)/g'
reject wrong_theory '/^tff(p1762,/s/theory(arithmetic)/theory(equality)/'
reject dropped_citation '/^tff(p1765,/s/, left\]/]/' 'step=p1765 rule=resolution verdict=UNKNOWN'
cp "$fixture/proof.p" "$stage/proof.p"
sed '/^tff(balance,/s/\$uminus(sk15)/sk15/' "$fixture/input" >"$stage/input"
check changed_original Unknown 'step=balance rule=file verdict=UNKNOWN'
sed '/^tff(goal,/s/ = sk12/ = $sum(sk12,1)/' "$fixture/input" >"$stage/input"
check changed_goal Unknown 'step=goal rule=file verdict=UNKNOWN'

for file in input proof.p; do
  sed 's/\$sum(1,size1/$sum(9007199254740993,size1/g;s/sk22)),1)/sk22)),9007199254740993)/g' \
    "$fixture/$file" >"$stage/$file"
done
check exact_large_integer VerifiedGood 'step=p1762 rule=arithmetic_tautology verdict=VALID'
sed '/^tff(p1762,/s/9007199254740993/9007199254740992/' "$stage/proof.p" >"$stage/altered.p"
mv "$stage/altered.p" "$stage/proof.p"
check adjacent_integer Unknown 'step=p1762 rule=arithmetic_tautology verdict=UNKNOWN'
