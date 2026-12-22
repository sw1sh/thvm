#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/integer-cut
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    echo "expected $status for $name" >&2
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}

# Malformed annotations can fail during parsing, before any step is checked.
# A later failure must not mask acceptance of the corrupted inference.
reject() {
  local name=$1 step=$2 expr=$3
  sed "/^tff($step,/$expr" "$fixture/proof.p" >"$stage/$name.p"
  if cmp -s "$fixture/proof.p" "$stage/$name.p"; then
    echo "unchanged mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if grep -Eq "typed step=$step .*verdict=VALID" "$stage/$name.log"; then
    echo "accepted altered $step in $name" >&2
    return 1
  fi
}

cp "$fixture/"{input,proof.p} "$stage"
check proof VerifiedGood
test "$(grep -c 'typed step=.*verdict=VALID' "$stage/proof.log")" = 17
for step in tv2 tv3 tv4 tv16; do
  grep -Eq "typed step=$step .*verdict=VALID" "$stage/proof.log"
done

reject changed_identity tv2 's/2, d/2, p/'
reject changed_sign tv2 's/ != / = /'
reject false_introduction tv2 's/status(thm)/status(esa)/'
reject extra_binding tv2 's/status(thm)/status(thm), bind(X,c)/'
reject wrong_parent tv2 's/\[tv1\]/[tv0]/'

reject missing_certificate tv3 's/, certificate(.*$/]))./'
reject malformed_weight tv3 's/h4:-1/h4:-1:1/'
reject quoted_weight tv3 "s/h4:-1/h4:'-1'/"
reject quoted_item tv3 "s/h4:-1/'h4':-1/"
reject repeated_item tv3 's/h4:-1/h4:-2, h4:1/'
reject spurious_zero tv3 's/h4:-1/h4:-1, h2:0/'
reject unused_row tv3 's/sum(\[r1/rounding(r3, [h4:1], 1), sum([r1/'
reject positive_equation tv3 's/h4:-1/h1:-1/'
reject oversized_sum tv3 's/r2:1\], -1/r2:1], -1152921504606846977/'
reject truncated_weight tv3 's/h4:-1/h4:/'
reject numeric_suffix tv3 's/h5:1/h5:1x/'
reject overflow tv3 's/h3:1/h3:9223372036854775808/'
reject overflow_product tv3 's/h3:1/h3:9223372036854775807/'
reject duplicate_name tv3 's/cut(c1, \[h5:1\], 1)/&, &/'
reject forward_reference tv3 's/cut(c1, \[h5:1\], 1), rounding(r1, \[h3:1, h4:1\], 2), rounding(r2, \[h4:-1, c1:1\], 2)/rounding(r2, [h4:-1, c1:1], 2), cut(c1, [h5:1], 1), rounding(r1, [h3:1, h4:1], 2)/'
reject missing_reference tv3 's/c1:1/c2:1/'
reject missing_hypothesis tv3 's/h5:1/h6:1/'
reject nonstrict_cut tv3 's/h5:1/h2:1/'
reject negative_inequality tv3 's/h3:1/h3:-1/'
reject wrong_equality_multiplier tv3 's/h4:-1/h4:1/'
reject zero_divisor tv3 's/h4:1\], 2/h4:1], 0/'
reject negative_divisor tv3 's/h4:1\], 2/h4:1], -2/'
reject inexact_cut tv3 's/h5:1\], 1/h5:1], 2/'
reject inexact_rounding tv3 's/h4:1\], 2/h4:1], 3/'
# Both rounded rows still cancel if a checker incorrectly rounds the p terms.
reject indivisible_coefficient tv3 's/2, p/3, p/'
reject shifted_bound tv3 's/2, d), 1/2, d), 2/'
reject reversed_strictness tv3 's/~ \$less/$less/'
reject truncated_certificate tv3 's/, sum(\[r1:1, r2:1\], -1)//'
reject wrong_floor tv3 's/r2:1\], -1/r2:1], 0/'
reject false_negative_result tv3 's/r2:1\], -1/r2:1], -2/'

reject trichotomy_endpoint tv4 's/2, d/2, p/'
reject trichotomy_sign tv4 's/ = / != /'
reject duplicate_comparison tv4 's/\$less(c, \$product(2, d))/$less($product(2, d), c)/'
reject unsupported_tag tv4 's/\[trichotomy\]/[unsupported]/'

# A positive multiple of a strict row may be divided exactly before
# cutting. The same change to the divisor alone is rejected above.
sed '/^tff(tv3,/s/h5:1\], 1/h5:3], 3/' "$fixture/proof.p" > "$stage/scaled.p"
check scaled VerifiedGood

sed 's/\$product(2,p)/$product(3,p)/' "$fixture/input" >"$stage/input"
cp "$fixture/proof.p" "$stage/altered.p"
check altered Unknown
grep -Fq 'step=tv7 rule=file verdict=UNKNOWN' "$stage/altered.log"
echo 'native typed integer cut, rounding and trichotomy: ok'
