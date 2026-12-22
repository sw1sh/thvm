#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

x_lower='$less(f(c),2)'
x_upper='$less(2,f(c))'
y_lower='~ $less(-4,f(d))'
y_upper='~ $less(f(d),-2)'
product='$product($product(f(c),f(c)),f(d))'
equality="\$sum($product,f(e)) = \$sum(-12,f(e))"

cat >"$stage/input" <<EOF
tff(c_type, type, c:\$int).
tff(d_type, type, d:\$int).
tff(e_type, type, e:\$int).
tff(f_type, type, f:\$int>\$int).
tff(g_type, type, g:\$int>\$int).
tff(xmin, axiom, ~ ($x_lower)).
tff(xmax, axiom, ~ ($x_upper)).
tff(ymin, axiom, \$less(-4,f(d))).
tff(ymax, axiom, \$less(f(d),-2)).
tff(goal, conjecture, $equality).
EOF

write_proof() {
  local name=$1 clause=$2
  cat >"$stage/$name.p" <<EOF
tff(lemma, plain, ($clause), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(xlo, axiom, ~ ($x_lower), file('input', xmin)).
tff(xhi, axiom, ~ ($x_upper), file('input', xmax)).
tff(ylo, axiom, \$less(-4,f(d)), file('input', ymin)).
tff(yhi, axiom, \$less(f(d),-2), file('input', ymax)).
tff(r1, plain, ($x_upper | $equality | $y_lower | $y_upper), inference(resolution, [status(thm)], [lemma, xlo])).
tff(r2, plain, ($equality | $y_lower | $y_upper), inference(resolution, [status(thm)], [r1, xhi])).
tff(r3, plain, ($equality | $y_upper), inference(resolution, [status(thm)], [r2, ylo])).
tff(r4, plain, $equality, inference(resolution, [status(thm)], [r3, yhi])).
tff(goal, conjecture, $equality, file('input', goal)).
tff(negative, negated_conjecture, ~ ($equality), inference(negated_conjecture, [status(cth)], [goal])).
tff(close, plain, \$false, inference(resolution, [status(thm)], [r4, negative])).
EOF
}

check() {
  local name=$1 status=$2 detail=$3
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log" ||
     ! grep -Fq "$detail" "$stage/$name.log"; then
    printf '%s: expected %s and %s\n' "$name" "$status" "$detail" >&2
    cat "$stage/$name.log" >&2
    return 1
  fi
}

reject_lemma() {
  write_proof "$1" "$2"
  check "$1" Unknown 'step=lemma rule=arithmetic_tautology verdict=UNKNOWN'
}

# f(c) = 2 and f(d) = -3; the free f(e) cancels from the difference.
write_proof exact "$x_lower | $x_upper | $equality | $y_lower | $y_upper"
write_proof permuted "$x_upper | $x_lower | $equality | $y_lower | $y_upper"
for name in exact permuted; do
  check "$name" VerifiedGood 'step=lemma rule=arithmetic_tautology verdict=VALID'
  grep -Fq 'step=close rule=resolution verdict=VALID' "$stage/$name.log"
done

reject_lemma wider_bound "$x_lower | $x_upper | $equality | ${y_lower/-4/-5} | $y_upper"
reject_lemma missing_bound "$x_lower | $x_upper | $equality | $y_lower"
reject_lemma duplicate_direction "$x_lower | $x_lower | $equality | $y_lower | $y_upper"
reject_lemma wrong_polarity "$x_lower | $x_upper | $equality | ${y_lower:2} | $y_upper"
reject_lemma nonunit_coefficient "\$less(\$product(2,f(c)),4) | $x_upper | $equality | $y_lower | $y_upper"
reject_lemma wrong_constant "$x_lower | $x_upper | ${equality/-12/-11} | $y_lower | $y_upper"
reject_lemma wrong_argument "$x_lower | $x_upper | ${equality/f(d)/f(e)} | $y_lower | $y_upper"
reject_lemma wrong_function "$x_lower | $x_upper | ${equality/f(d)/g(d)} | $y_lower | $y_upper"
reject_lemma unused_bounds "$x_lower | $x_upper | $equality | $y_lower | $y_upper | \$less(f(e),0) | \$less(0,f(e))"

# Substitution would square 2^64. A wrapped product could match zero.
wide=18446744073709551616
reject_lemma overflow "\$less(f(c),$wide) | \$less($wide,f(c)) | $product = 0 | $y_lower | $y_upper"

sed '/^tff(close,/s/, negative\]/]/' "$stage/exact.p" >"$stage/missing_citation.p"
check missing_citation Unknown 'step=close rule=resolution verdict=UNKNOWN'

sed '/^tff(ymin,/s/-4/-5/' "$stage/input" >"$stage/changed.input"
mv "$stage/changed.input" "$stage/input"
cp "$stage/exact.p" "$stage/wrong_original.p"
check wrong_original Unknown 'step=ylo rule=file verdict=UNKNOWN'

echo 'native typed fixed-atom arithmetic: ok'
