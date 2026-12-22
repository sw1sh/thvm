#!/usr/bin/env bash
# Usage: bash native_tff_scalar.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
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
    grep -Eq 'typed scalar (identity|implication) verified: 6 records' "$log"
  fi
}

sample() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" VerifiedGood
}

mutate() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  local src=$stage/base dest=$stage/$1.p
  if [[ $# == 3 ]]; then
    src=$stage/original
    dest=$stage/input
  fi
  sed "$2" "$src" > "$dest"
  if cmp -s "$src" "$dest"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

cat > "$stage/original" <<'INPUT'
tff(rel_d,type,rel: $int > $o).
tff(goal,conjecture,(rel($sum(4,-1)) => rel(3))).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start,conjecture,(~ (rel(3)) | rel(3)),file('input',goal)).
tff(neg,negated_conjecture,~ ((~ (rel(3)) | rel(3))),inference(negated_conjecture,[status(cth)],[start])).
tff(split,plain,(rel(3) & ~ rel(3)),inference(skolemize,[status(thm)],[neg])).
tff(left,plain,~ rel(3),inference(clausify,[status(thm)],[split])).
tff(right,plain,rel(3),inference(clausify,[status(thm)],[split])).
tff(end,plain,$false,inference(resolution,[status(thm)],[left,right])).
% SZS output end Proof for input
PROOF
sample predicate
mutate false_sum 's/4,-1/4,-2/' input
mutate wrong_predicate 's/=> rel/=> other/' input
mutate forged_declaration 's/rel: /unknown: /' input
mutate wrong_argument_sort 's/\$int/$real/' input
mutate wrong_result_sort 's/\$o/$int/' input
mutate mixed_sum 's/4,-1/4,-1.0/' input
mutate changed_connective 's/=>/\&/' input
mutate wrong_role 's/conjecture/axiom/' input
mutate wrong_file_tag 's/,goal))/,bad))/'
mutate wrong_all_values 's/rel(3)/rel(4)/g'
mutate wrong_all_predicates 's/rel(/other(/g'
mutate wrong_negation '/^tff(neg,/s/~ ((/((/'
mutate wrong_split '/^tff(split,/s/&/|/'
mutate wrong_projection '/^tff(left,/s/~ rel/rel/'
mutate wrong_second '/^tff(right,/s/rel(3)/rel(4)/'
mutate missing_parent 's/left,right/left/'
mutate duplicate_parent 's/left,right/left,left/'
mutate changed_ancestor '/^tff(left,/s/\[split\]/[neg]/'
mutate wrong_status '/^tff(split,/s/status(thm)/status(esa)/'
mutate extra_detail '/^tff(end,/s/))\.$/),[status(cth)])./'
mutate unsupported 's/skolemize/unsupported/'
mutate wrong_final '/^tff(end,/s/\$false/$true/'

cat > "$stage/original" <<'INPUT'
tff(goal,conjecture,(! [T:$int] : (($product(T,-4) = 12) => (T = -3)))).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(val_d,type,val: $int).
tff(start,conjecture,(! [T:$int] : (~ (T = -3) | T = -3)),inference(theory_normalization,[status(thm)],[file('input',goal)])).
tff(neg,negated_conjecture,~ (! [T:$int] : (~ (T = -3) | T = -3)),inference(negated_conjecture,[status(cth)],[start])).
tff(split,plain,(val = -3 & val != -3),inference(skolemize,[status(esa),new_symbols(skolem,[val]),bind(T,val)],[neg])).
tff(left,plain,val != -3,inference(clausify,[status(thm)],[split])).
tff(right,plain,val = -3,inference(clausify,[status(thm)],[split])).
tff(end,plain,$false,inference(resolution,[status(thm)],[left,right])).
% SZS output end Proof for input
PROOF
sample integer
mutate coefficient 's/T,-4/T,-6/' input
mutate sign 's/T,-4/T,4/' input
mutate nonintegral 's/= 12/= 13/' input
mutate zero_coefficient 's/T,-4) = 12/T,0) = 0/' input
mutate nonlinear 's/T,-4) = 12/T,T) = 9/' input
mutate changed_consequent 's/T = -3/T = 3/' input
mutate input_variable 's/(T,-4)/(S,-4)/' input
mutate input_sort 's/\$int/$rat/' input
mutate original_quantifier 's/! \[/? [/' input
mutate unexpected_symbol 's/(T,-4)/(val,-4)/' input
mutate changed_all 's/-3/-4/g'
mutate normalized_sign '/^tff(start,/s/~ (T/(T/'
mutate replaced_var '/^tff(start,/s/(T =/(Z =/'
mutate wrong_binding 's/bind(T,val)/bind(T,foo)/'
mutate wrong_binder 's/bind(T,val)/bind(U,val)/'
mutate quoted_variable "s/bind(T,val)/bind('T',val)/"
mutate wrong_symbol 's/skolem,\[val\]/skolem,[u]/'
mutate extra_symbol 's/skolem,\[val\]/skolem,[val,u]/'
mutate unlisted_symbol '/^tff(split,/s/val =/other =/'
mutate missing_esa 's/status(esa)/status(thm)/'
mutate skolem_type '/^tff(val_d,/s/\$int/$real/'
mutate skolem_arity '/^tff(val_d,/s/\$int/$int > $int/'
mutate skolem_neg '/^tff(split,/s/val !=/val =/'
mutate duplicate 's/tff(right,/tff(left,/'
mutate close_rule 's/resolution/unknown/'
mutate unsupported_source 's/theory_normalization/unknown/'
mutate wrong_parent 's/\[left,right\]/[split,right]/'

cat > "$stage/original" <<'INPUT'
tff(goal,conjecture,(! [R:$rat] : ($sum(R,$uminus(R)) = 0/1))).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start,conjecture,$true,inference(theory_normalization,[status(thm)],[file('input',goal)])).
tff(neg,negated_conjecture,$false,inference(negated_conjecture,[status(cth)],[start])).
tff(normal,plain,$false,inference(nnf_transformation,[status(thm)],[neg])).
tff(sk,plain,$false,inference(skolemisation,[status(esa)],[normal])).
tff(cl,plain,$false,inference(cnf_transformation,[status(esa)],[sk])).
tff(end,plain,$false,inference(evaluation,[status(thm)],[cl])).
% SZS output end Proof for input
PROOF
sample rational
mutate false_identity 's/0\/1/1\/1/' input
mutate coefficient_identity 's/\$uminus(R)/R/' input
mutate undeclared_variable 's/\$uminus(R)/$uminus(U)/' input
mutate nonlinear_identity 's/\$sum(R,\$uminus(R))/\$difference(\$product(R,R),\$product(R,R))/' input
mutate sort_identity 's/\$rat/$int/' input
mutate bound_identity 's/! \[/? [/' input
mutate extra_binder 's/R:\$rat/R:$rat,U:$rat/' input
mutate attribution 's/,goal)]/,other)]/'
mutate unreported_fold "s/inference(theory_normalization,.*\\[file(.*)\\])/file('input',goal)/"
mutate identity_status '/^tff(start,/s/status(thm)/status(esa)/'
mutate identity_label 's/theory_normalization/normalization/'
mutate final 's/\[cl\]/[normal]/'
echo 'tff(goal,conjecture,(! [Z:$rat] : ($sum($product(1/3,Z),$product(2/3,Z)) = Z))).' > "$stage/original"
sample weighted
mutate rounding 's#2/3#3/4#' input
echo 'tff(goal,conjecture,(! [Z:$real] : ($sum(Z,0.125) = $sum(0.125,Z)))).' > "$stage/original"
sample real
mutate decimal_precision 's/0\.125,Z/0.12500000000000001,Z/' input
mutate overflow 's/0\.125/$product(100000000000000000000.0,100000000000000000000.0)/g' input

if [[ $# -ge 2 ]]; then
  for id in ARI084_1 ARI105_1 NUM904_1; do
    cp "$2/$id/input" "$stage/input"
    cp "$2/$id/proof.p" "$stage/$id.p"
    check "$id" VerifiedGood
  done
fi
echo 'Typed scalar implication and identity checks passed'
