#!/usr/bin/env bash
# Usage: bash native_tff_fold_witness.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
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
    grep -Fq 'typed literal witness verified: 4 records' "$log"
  fi
}

sample() {
  local name=$1
  printf 'tff(goal,conjecture,(%s)).\n' "$2" > "$stage/base_input"
  cp "$stage/base_input" "$stage/input"
  cat > "$stage/base" <<PROOF
% SZS output start Proof for input
tff(start, conjecture, $3, inference(theory_normalization, [status(thm)], [file('input', goal)])).
tff(negative, negated_conjecture, ~ ($3), inference(negated_conjecture, [status(cth)], [start])).
tff(instance, plain, ~ ($4), inference(instantiation, [status(thm), $5], [negative])).
tff(end, plain, \$false, inference(evaluation, [status(thm)], [instance])).
% SZS output end Proof for input
PROOF
  cp "$stage/base" "$stage/$name.p"
  check "$name" VerifiedGood
}

reject() {
  cp "$stage/base_input" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  local src=$stage/base dest=$stage/$1.p
  if [[ $# == 3 ]]; then
    src=$stage/base_input
    dest=$stage/input
  fi
  sed "$2" "$src" > "$dest"
  if cmp -s "$src" "$dest"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

sum='? [X: $int] : $sum(X, -2) = 3'
sample integer "$sum" "$sum" '$sum(5, -2) = 3' 'bind(X, 5)'
reject input_name 's/goal/other/' input
reject input_role 's/conjecture/axiom/' input
reject input_type 's/\$int/$rat/' input
reject input_op 's/\$sum/$product/' input
reject input_quantifier 's/? \[/! [/' input
reject input_coefficient 's/-2/-3/' input
reject free_variable 's/(X,/(Y,/' input
reject input_result 's/= 3/= 4/' input
reject tag 's/, goal)]/, other)]/'
reject no_file 's/\[file(.*)\]/[]/'
reject wrong_citation 's/file(/assumption(/'
reject source 's/theory_normalization/unknown/'
reject wrong_status 's/status(cth)/status(thm)/'
reject wrong_role 's/, negated_conjecture,/, plain,/'
reject name_reuse 's/tff(instance,/tff(negative,/'
reject skipped 's/\[negative\]/[start]/'
reject malformed 's/bind(X, 5)/bind(X, 5):extra/'
reject unsupported 's/instantiation/resolution/'
reject wrong_sort '/^tff(start,/s/\$int/$real/'
reject changed_negation '/^tff(negative,/s/~ (/( /'
reject changed_scope '/^tff(negative,/s/(X,/(Y,/'
reject changed_variable 's/bind(X,/bind(Y,/'
reject numeral 's/bind(X, 5)/bind(X, 6)/'
reject variable 's/bind(X, 5)/bind(X, X)/'
reject nonliteral 's/bind(X, 5)/bind(X, $sum(2, 3))/'
reject quoted "s/bind(X, 5)/bind(X, '5')/"
reject mixed 's/bind(X, 5)/bind(X, 5.0)/'
reject false_instance '/^tff(instance,/s/5/6/g'
reject true_but_changed '/^tff(instance,/s/\$sum(5, -2)/$sum(5, -2.0)/'
reject true_but_reordered '/^tff(instance,/s/\$sum(5, -2)/$sum(-2, 5)/'
reject changed_conclusion '/^tff(instance,/s/~ (/( /'
reject altered_close 's/\$false/$true/'
reject close_rule 's/evaluation/unknown/'
reject extra_info '/^tff(end,/s/))\.$/),[status(cth)])./'
reject extra_parent 's/\[instance\]/[instance,start]/'

pair='? [X: $rat, Y: $rat] : $less(X, Y)'
sample rational "$pair" "$pair" '$less(0/1, 1/1)' 'bind(X, 0/1), bind(Y, 1/1)'
reject swapped 's/bind(X, 0\/1), bind(Y, 1\/1)/bind(Y, 1\/1), bind(X, 0\/1)/'
reject duplicate_bind 's/bind(Y,/bind(X,/'
reject missing_bind 's/, bind(Y, 1\/1)//'
reject duplicate_variable 's/Y: \$rat/X: $rat/g'
reject changed_relation 's/\$less(/$lesseq(/g'
reject reversed 's/\$less(X, Y)/$less(Y, X)/g'
reject variable_dropped 's/\$less(X, Y)/$less(X, X)/' input
reject exchanged_variable '/^tff(negative,/s/\$less(X, Y)/$less(Y, X)/'
reject valid_unbound 's/bind(Y, 1\/1)/bind(Y, 2\/1)/'
reject instance_only 's/0\/1, 1\/1/0\/1, 2\/1/'
reject zero_denominator 's#1/1#1/0#g'
reject negative_denominator 's#1/1#1/-1#g'
reject slash_twice 's#1/1#1/1/1#g'
reject spaced_slash 's#bind(Y, 1/1)#bind(Y, 1 /1)#'
reject padded_denominator 's#bind(Y, 1/1)#bind(Y, 1/01)#'
reject alias_numeral 's#bind(Y, 1/1)#bind(Y, 2/2)#'
reject wrong_domain 's#1/1#1#g'
reject reflexive 's#1/1#0/1#g'
reject compound_parent 's#\[instance\]#[instance/1]#'

rat='? [X: $rat] : $less(X, -13/4)'
sample signed "$rat" "$rat" '$less(-17/4, -13/4)' 'bind(X, -17/4)'
reject changed_bound 's#-13/4#-14/4#g'
reject wrong_sign 's#-17/4#17/4#g'
reject decimal_binding 's#-17/4#-4.25#g'
reject hidden_sign 's#bind(X, -17/4)#bind(X, -17/4):detail#'

repeat='? [X: $int] : $sum(X, X) = 4'
sample repeated "$repeat" "$repeat" '$sum(2, 2) = 4' 'bind(X, 2)'
reject inconsistent 's/2, 2/1, 3/'
reject unused_binder 's/X: \$int/X: $int, Y: $int/' input

sample real '? [Y: $real] : $product(14.25,-0.08) = Y' '? [Y: $real] : -1.14 = Y' \
  '-1.14 = -1.14' 'bind(Y, -1.14)'
reject altered_input 's/-0\.08/0.08/' input
reject near_boundary 's/-1\.14/-1.14000000000000000001/g'
reject false_witness 's/bind(Y, -1\.14)/bind(Y, 1.14)/'
reject hidden_binder 's/\$product(14\.25,/$product(Y,/' input
reject exponent 's/-1\.14/-1.14E0/g'
reject equivalent_rat 's#-1\.14#-57/50#g'
reject switch_sides '/^tff(start,/s/-1\.14 = Y/Y = -1.14/'
reject closed_overflow 's/14\.25,-0\.08/100000000000000000000.0,-100000000000000000000.0/' input

if [[ $# -ge 2 ]]; then
  for id in ARI076_1 ARI195_1 ARI201_1 ARI455_1; do
    cp "$2/$id/input" "$stage/input"
    cp "$2/$id/proof.p" "$stage/$id.p"
    check "$id" VerifiedGood
  done
fi
echo 'Typed literal witnesses and refusal controls passed'
