#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/swc434
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2 step=$3 rule=$4 verdict=$5
  local log=$stage/$name.log
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$log" 2>&1 ||
     ! grep -q "^% SZS status $status " "$log" ||
     ! grep -Fq "typed step=$step rule=$rule verdict=$verdict" "$log"; then
    echo "$name expected $status at $step ($rule)" >&2
    tail -10 "$log" >&2
    return 1
  fi
}
reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed "/^tff($step,/$edit" "$stage/original.p" >"$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    echo "ineffective mutation $name" >&2
    return 1
  fi
  check "$name" Unknown "$step" "$rule" UNKNOWN
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood p105 equality_resolution VALID
grep -Fq 'typed proof_formulas=84 proof_declarations=1 proof_unread=0 problem_formulas=18 problem_declarations=17 problem_unread=0' "$stage/original.log"
test "$(grep -c 'typed step=.*verdict=VALID' "$stage/original.log")" = 84
for step in p85 p55 p61; do
  grep -Fq "typed step=$step rule=superposition verdict=VALID" "$stage/original.log"
done
grep -Fq 'typed step=p56 rule=polynomial_evaluation verdict=VALID' "$stage/original.log"

# The fourth inherited guard is the upper endpoint for the instance at 3.
reject fourth_offset p85 superposition 's/\$sum(-2,\$sum(X1,-1))/$sum(-3,$sum(X1,-1))/'
reject fourth_missing p85 superposition 's/ | \$less(0,\$sum(-2,\$sum(X1,-1)))//'
reject fourth_variable p85 superposition 's/\$sum(-2,\$sum(X1,-1))/$sum(-2,$sum(X0,-1))/'
reject outside_endpoint p100 theory_instantiation 's/u2(3,X0)/u2(4,X0)/'

# Only the inner call is rewritten. Preserve both layers of the affine context.
reject outer_offset p55 superposition 's/\$sum(\$product(2,X0),1)/$sum($product(2,X0),2)/'
reject outer_scale p55 superposition 's/\$product(2,X0)/$product(3,X0)/'
reject inner_scale p61 superposition 's/\$product(2,X0)/$product(3,X0)/'
reject outer_layer p61 superposition 's/\$product(2,\$sum(1,/$product(3,$sum(1,/'
reject wrong_parent p61 superposition 's/\[p38, p56\]/[p38, c5]/'

# p56 reorients the equation and permutes binders. One renaming must work everywhere.
reject swapped_args p56 polynomial_evaluation 's/u1(X1,X0)/u1(X0,X1)/'
reject shifted_guard p56 polynomial_evaluation 's/\$sum(-1,X1)/$sum(-1,X0)/'
reject wrong_sign p56 polynomial_evaluation 's/ = / != /'
reject wrong_theory p56 polynomial_evaluation 's/theory(arithmetic)/c5/'
reject wrong_fold f12 file 's/g2 = 3/g2 = 4/'
reject other_constant f12 file 's/g2 = 3/g0 = 3/'
reject wrong_source f12 file 's/formula_13/formula_2/'

# p97 is a negative unit, but only p104 has identical sides.
reject nonreflexive p105 equality_resolution 's/\[p104\]/[p97]/'
reject positive_unit p105 equality_resolution 's/\[p104\]/[c14]/'
reject extra_parent p105 equality_resolution 's/\[p104\]/[p104, p97]/'
reject wrong_status p105 equality_resolution 's/status(thm)/status(cth)/'

sed 's/f1(X) = \$sum(1,\$sum(X,X))/f1(X) = $sum(2,$sum(X,X))/' "$fixture/input" >"$stage/input"
if cmp -s "$fixture/input" "$stage/input"; then
  echo 'ineffective original mutation' >&2
  exit 1
fi
cp "$stage/original.p" "$stage/changed.p"
check changed Unknown f2 theory_normalization UNKNOWN
echo 'native typed SWC434_1 replay: 84 valid steps and 21 negative controls'
