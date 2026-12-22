#!/usr/bin/env bash
# Usage: bash native_tff_early_fold.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
set -euo pipefail
checker=${1:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=5 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
  if [[ $status == VerifiedGood ]]; then
    grep -Fq 'typed ground fold verified: 6 records' "$log"
  fi
}

cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start, conjecture, $true, file('input', goal)).
tff(negative, negated_conjecture, $false, inference(negated_conjecture, [status(cth)], [start])).
tff(normal, plain, $false, inference(nnf_transformation, [status(thm)], [negative])).
tff(sk, plain, $false, inference(skolemisation, [status(esa)], [normal])).
tff(cl, plain, $false, inference(cnf_transformation, [status(esa)], [sk])).
tff(end, plain, $false, inference(evaluation, [status(thm)], [cl])).
% SZS output end Proof for input
PROOF
literal() {
  printf 'tff(goal,conjecture,(%s)).\n' "$3" > "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" "$2"
}

# Original ground literals of five retained proofs with renamed records.
literal int_order VerifiedGood '$greatereq(-4,-4)'
literal int_sum VerifiedGood '$sum(2,$uminus(2)) = 0'
literal real_order VerifiedGood '~ $less(-3.25,-8.69)'
literal real_sum VerifiedGood '$sum(5.55,-3.05) = 2.5'
literal int_difference VerifiedGood '$less(-15,$difference(0,-15))'
literal rat_product VerifiedGood '$product(1/3,6/5) = 2/5'
literal negated_eq VerifiedGood '~ (2 != 2)'
literal distinct VerifiedGood '1 != 2'
literal rational_order VerifiedGood '$lesseq(-4/5,-2/3)'
literal decimal_order VerifiedGood '$greater(9007199254740993.0,9007199254740992.0)'

literal strict Unknown '$greater(-4,-4)'
literal wrong_sign Unknown '$sum(2,$uminus(-2)) = 0'
literal wrong_negation Unknown '$less(-3.25,-8.69)'
literal wrong_decimal Unknown '$sum(5.55,-3.04) = 2.5'
literal wrong_offset Unknown '$less(-15,$difference(-30,-15))'
literal rounded Unknown '9007199254740993.0 = 9007199254740992.0'
literal wrong_fraction Unknown '$product(1/3,6/5) = 3/5'
literal bad_denominator Unknown '2/0 = 2/0'
literal mixed_comparison Unknown '$less(1,2.0)'
literal mixed_operation Unknown '$sum(1,2/1) = 3/1'
literal bad_arity Unknown '$sum(1,2,3) = 6'
literal uninterpreted Unknown 'f(2) = f(2)'
literal quoted Unknown "'\$less'(1,2)"
literal exponent Unknown '1.0E2 = 100.0'
literal cast Unknown '$to_int(1.0) = 1'
literal division Unknown '$quotient(2/1,1/1) = 2/1'
literal oversize Unknown '10000000000000000000000000000000000 = 10000000000000000000000000000000000'
literal product_overflow Unknown '$greater($product(100000000000000000000,100000000000000000000),0)'
literal cross_overflow Unknown '$less(100000000000000000000/100000000000000000001,100000000000000000001/100000000000000000002)'
literal quantified Unknown '! [X:$int] : (X = X)'
literal compound Unknown '(1 = 1) & (2 = 2)'
literal bare_boolean Unknown '$true'

nested=1
for _ in {1..11}; do
  nested="\$uminus($nested)"
done
literal depth_limit VerifiedGood "$nested = -1"
literal depth_exceeded Unknown "\$uminus($nested) = 1"
balanced=1
for _ in {1..5}; do
  balanced="\$sum($balanced,$balanced)"
done
literal size_limit VerifiedGood "$balanced = 32"
literal size_exceeded Unknown "$balanced = \$uminus(-32)"

reject() {
  sed "$2" "$stage/base" > "$stage/$1.p"
  if cmp -s "$stage/base" "$stage/$1.p"; then
    echo "Missing proof mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}
printf 'tff(goal,conjecture,1 = 1).\n' > "$stage/input"
reject tag 's/, goal))/, unrelated))/'
reject role 's/, conjecture,/, axiom,/'
reject false_leaf 's/\$true/\$false/'
reject negative_role 's/, negated_conjecture,/, plain,/'
reject status 's/status(cth)/status(thm)/'
reject source "s/file('input', goal)/inference(theory_normalization, [status(thm)], [file('input', goal)])/"
reject duplicate 's/tff(sk,/tff(normal,/'
reject skipped '/^tff(normal,/d'
reject invalid_parent 's/\[normal\]/[negative]/'
reject forward 's/\[normal\]/[cl]/'
reject two_parents 's/\[normal\]/[normal,negative]/'
reject wrong_rule 's/nnf_transformation/unsupported/'
reject witness '/^tff(sk,/s/status(esa)/status(esa), new_symbols(skolem,[s])/'
reject changed_step '/^tff(cl,/s/\$false/\$true/'
reject close_rule 's/inference(evaluation/inference(resolution/'
reject close_parent 's/\[cl\]/[sk]/'
reject close_truth '/^tff(end,/s/\$false/\$true/'
reject extra_info '/^tff(end,/s/))\.$/),[status(cth)])./'
cp "$stage/base" "$stage/context.p"
printf 'tff(goal,axiom,1 = 1).\n' > "$stage/input"
check context Unknown
printf 'tff(goal,conjecture,1 = 1).\ntff(extra,axiom,1 = 2).\n' > "$stage/input"
check context Unknown
if [[ -n ${2:-} ]]; then
  for id in ARI047_1 ARI130_1 ARI354_1 ARI414_1 ARI538_1; do
    cp "$2/$id/input" "$stage/input"
    cp "$2/$id/proof.p" "$stage/$id.p"
    check "$id" VerifiedGood
  done
fi
echo 'Ground folded TFF literals and refusal controls passed'
