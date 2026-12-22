#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww648
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'lifted TFF verified: 65 formulas, 9 witnesses' "$stage/target.check"
grep -Fq 'step=p1555 rule=evaluation verdict=VALID' "$stage/target.check"
grep -Fq 'step=p4991 rule=equality_resolution verdict=VALID' "$stage/target.check"

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
sed '/^tff(c42,/s/X2/Tail/g' "$stage/target.proof" > "$stage/rename.proof"
if cmp -s "$stage/target.proof" "$stage/rename.proof"; then
  exit 1
fi
check rename VerifiedGood

for i in 2 3 4 5 6 7 8 9 10; do
  reject "absent-$i" "proof_witness_$i" 'd'
  reject "binding-$i" f57_sk "s/, bind([^,]*,sk$i)//"
done
reject scope f57_sk 's/bind(X,sk2)/bind(Y,sk2)/'
reject order f57_sk 's/\[sk2,sk3,/[sk3,sk2,/'
reject name f57_sk 's/bind(X,sk2)/bind(X,sk3)/'
reject capture f57_sk 's/t2tb3(sk8)/t2tb3(X9)/'
reject normalized f57_nnf 's/~ (\$less/(\$less/'
reject status c42 's/status(thm)/status(esa)/'
reject source c42 's/\[f31\]/[f34]/'
reject body c42 's/cons(X0,X1,X2)/cons(X0,X2,X1)/'
reject variable c42 's/X2:uni/X2:list_a1/'
reject parent p200 's/, c45//'
reject computation p422 's/,1)/,2)/'
reject theory p1555 's/theory(arithmetic)/theory(other)/'
reject duplicate proof_witness_2 'p'
reject extra proof_witness_2 'a\
tff(extra,type,unused:list_a1).'
reject different f57_sk 's/sk2/sk3/g'
reject swapped f57_sk 's/t2tb3(sk8)/t2tb3(sk5)/'
reject sort proof_witness_2 's/list_a1/uni/'
reject coefficient p1555 's/,1)/,2)/'
reject demodulator p4989 's/, p1555//'
reject conclusion p4991 's/p4990/p1555/'
reject rule p4991 's/equality_resolution/unsupported/'
sed '/^tff(wP_parameter_convolution_rec,conjecture,/,/^$/s/length(a1,t2tb3(X))/length(a1,t2tb3(Y))/' "$fixture/input" > "$stage/input"
if cmp -s "$stage/input" "$fixture/input"; then
  exit 1
fi
cp "$stage/target.proof" "$stage/changed-original.proof"
check changed-original Unknown
