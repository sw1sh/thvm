#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/real-witness
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    printf '%s: expected %s\n' "$name" "$status" >&2
    cat "$stage/$name.log" >&2
    return 1
  fi
}

reject() {
  local name=$1 mutation=$2
  sed "$mutation" "$fixture/proof.p" >"$stage/$name.p"
  if cmp -s "$stage/$name.p" "$fixture/proof.p"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood
grep -Fq 'step=tv3 rule=evaluation verdict=VALID' "$stage/original.log"
sed '/^tff(tv2,/s/7\.2/7.3/g' "$fixture/proof.p" >"$stage/interior.p"
check interior VerifiedGood
sed -e '/^tff(tv1,/s/X/A/g' -e '/^tff(tv1,/s/Y/B/g' \
    -e '/^tff(tv2,/s/bind(X,/bind(A,/' -e '/^tff(tv2,/s/bind(Y,/bind(B,/' \
    "$fixture/proof.p" >"$stage/alpha.p"
check alpha VerifiedGood

# Change both the binding and the instance to isolate the arithmetic checks.
reject nonintegral_x '/^tff(tv2,/s/5\.0/4.9/g'
reject false_boundary '/^tff(tv2,/s/7\.2/7.1/g'
reject near_boundary '/^tff(tv2,/s/7\.2/7.19999999999999999999/g'
reject quoted_bind "/^tff(tv2,/s/bind(X, 5\.0)/bind(X, '5.0')/"
reject exponent '/^tff(tv2,/s/bind(X, 5\.0)/bind(X, 5.0e+)/'
reject lossy_bind '/^tff(tv2,/s/bind(X, 5\.0)/bind(X, 5.0:details)/'
reject wrong_value '/^tff(tv2,/s/bind(X, 5\.0)/bind(X, 6.0)/'
reject valid_but_unbound '/^tff(tv2,/s/bind(Y, 7\.2)/bind(Y, 7.3)/'
reject forged_negation '/^tff(tv1,/s/~ (?/(?/'
reject changed_scope '/^tff(tv1,/s/\$is_int(X)/$is_int(Y)/'
reject wrong_quantifier '/^tff(tv1,/s/? \[/! [/'
reject hidden_details '/^tff(tv2,/s/bind(X, 5\.0)/bind(X, 5.0):extra/'
reject extra_parent '/^tff(tv3,/s/\[tv2\]/[tv2,tv1]/'
reject wrong_terminal_rule '/^tff(tv3,/s/inference(evaluation,/inference(unknown_rule,/'
reject wrong_sort '/^tff(tv1,/s/X: \$real/X: $int/'
reject wrong_order '/^tff(tv0,/s/\$product(-1\.5, X)/$product(-1.5, Y)/'
reject duplicate_scope '/^tff(tv0,/s/Y: \$real/X: $real/'
reject wrong_status '/^tff(tv1,/s/status(cth)/status(thm)/'
reject wrong_parent '/^tff(tv2,/s/\[tv1\]/[tv0]/'
reject name_reuse '/^tff(tv3,/s/tv3/tv2/'
reject wrong_end '/^tff(tv3,/s/\$false/$true/'
reject integer_bind '/^tff(tv2,/s/bind(X, 5\.0)/bind(X, 5)/'
reject integer_instance '/^tff(tv2,/s/5\.0/5/g'
reject changed_operator '/^tff(tv2,/s/\$sum(\$product(4\.0, 5\.0), 7\.2)/$difference($product(4.0, 5.0), 7.2)/'
reject free_variable '/^tff(tv2,/s/\$is_int(5\.0)/$is_int(X)/'
reject unbound_name '/^tff(tv2,/s/bind(X, 5\.0)/bind(Z, 5.0)/'
reject duplicate_bind '/^tff(tv2,/s/bind(Y, 7\.2)/bind(X, 7.2)/'
reject missing_bind '/^tff(tv2,/s/, bind(Y, 7\.2)//'
reject missing_original_citation '/^tff(tv0,/s/\[file(.*)\]/[]/'
reject wrong_original_name '/^tff(tv0,/s/, prove)]/, other)]/'
reject missing_evaluation_citation '/^tff(tv3,/s/\[tv2\]/[]/'

# These products exceed the exact comparison limit. Double precision
# would make the two decimal values equal.
sed 's/\$lesseq(\$sum(\$product(-1.5,X),Y),0.25)/$lesseq(0.50000000000000000000000000000002,0.50000000000000000000000000000001)/' "$fixture/input" >"$stage/input"
sed 's/\$less(0.25, \$sum(\$product(-1.5, [^)]*), [^)]*))/$less(0.50000000000000000000000000000001, 0.50000000000000000000000000000002)/g' "$fixture/proof.p" >"$stage/overflow.p"
test "$(grep -c '00000002' "$stage/overflow.p")" -eq 3
check overflow Unknown

sed 's/-13\.0/-13.1/' "$fixture/input" >"$stage/input"
if cmp -s "$stage/input" "$fixture/input"; then
  printf 'changed_original: mutation did not change the input\n' >&2
  exit 1
fi
cp "$fixture/proof.p" "$stage/changed_original.p"
check changed_original Unknown

echo 'native typed real witness: ok'
