#!/usr/bin/env bash
# Usage: tests/atp/native_tff_num860.sh [CHECKER [INPUT PROOF]]
set -euo pipefail

if [[ $# == 2 || $# -gt 3 ]]; then
  echo "usage: $0 [CHECKER [INPUT PROOF]]" >&2
  exit 2
fi
root=$(cd "$(dirname "$0")/../.." && pwd)
fixture=$root/tests/atp/data/tfa/native_replay/num860
checker=${1:-$root/bin/FindProof}
input=${2:-$fixture/input}
proof=${3:-$fixture/proof.p}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2 step=$3 rule=$4 verdict=$5
  local log=$stage/$name.log
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log" ||
     { [[ $rule != - ]] && ! grep -Fq "typed step=$step rule=$rule verdict=$verdict" "$log"; }; then
    printf '%s: expected %s at %s (%s)\n' "$name" "$status" "$step" "$rule" >&2
    tail -10 "$log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/original.p" >"$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown "$step" "$rule" UNKNOWN
}

# Keep the inner envelope so every file('input',...) binds to the staged problem.
cp "$input" "$stage/input"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$proof" >"$stage/original.p"
check original VerifiedGood sat_ref avatar_sat_refutation VALID
grep -Fq 'typed proof_formulas=276 proof_declarations=50 proof_unread=0 problem_formulas=9 problem_declarations=7 problem_unread=0' "$stage/original.log"
test "$(grep -c 'typed step=.*verdict=VALID' "$stage/original.log")" = 276
while read -r count rule; do
  test "$(grep -Fc " rule=$rule verdict=VALID" "$stage/original.log")" = "$count"
done <<'COUNTS'
9 file
3 nnf_transformation
1 negated_conjecture
4 skolemisation
22 cnf_transformation
77 resolution
9 superposition
4 evaluation
6 arithmetic_tautology
44 introduced
44 avatar_component_clause
40 avatar_split_clause
12 avatar_contradiction_clause
1 avatar_sat_refutation
COUNTS

# Declaration errors can precede the per-step trace.
reject witness_result proof_witness_0 - 's/>\$int/>$o/'
reject witness_arity proof_witness_2 - 's/\$int\*\$int\*\$int/$int*$int/'
reject duplicate_witness proof_witness_4 - 's/sk4:/sk3:/'
reject guard_type proof_guard_1 - 's/spl65:\$o/spl65:$int/'
reject missing_guard proof_guard_147 - 'd'

reject axiom_source f5 file 's/model_ub_3/model_max_3/'
reject axiom_bound f5 file 's/\$less(N,summation(Z))/$less(Z,summation(Z))/'
reject conjecture f8 file 's/minsol_model_max(X,Y,Z)/minsol_model_max(Y,X,Z)/'
reject negation_parent f8_neg negated_conjecture 's/\[f8\]/[f7]/'
reject nested_quantifier f5_nnf nnf_transformation 's/? \[Z:/! [Z:/'
reject nested_negation f7_nnf nnf_transformation 's/~ (model_ub(X,Y,Z))/model_ub(X,Y,Z)/'
reject reversed_bound f6_nnf nnf_transformation 's/\$less(Z,N)/$less(N,Z)/'
reject witness_body f5_sk skolemisation 's/sk0(X,Y,N)/sk0(Y,X,N)/'
reject witness_binding f5_sk skolemisation 's/bind(Z,sk0(X,Y,N))/bind(Z,sk0(X,Y,Y))/'
reject renamed_universal f5_sk skolemisation 's/summation(X4)/summation(N)/'
reject reused_witness f7_sk skolemisation 's/sk2/sk0/g'
reject captured_witness f7_sk skolemisation 's/sk2(X,Y,N)/sk2(X,Y,Z)/g'
reject missing_binding f8_sk skolemisation 's/, bind(Z,sk5)//'
reject wrong_polarity f8_sk skolemisation 's/~ (minsol_model_max(sk3,sk4,sk5))/minsol_model_max(sk3,sk4,sk5)/'

# Distribution must select a whole clause and use one binder map.
reject dropped_disjunct c11 cnf_transformation 's/~ (ub(X0,X1,X4)) | //'
reject merged_variables c0 cnf_transformation 's/summation(X1)/summation(X0)/'
reject wrong_projection c10 cnf_transformation 's/sk0(X0,X1,X2)/sk0(X1,X0,X2)/'
reject wrong_distribution c21 cnf_transformation 's/ | minsol_model_max/ | ~ minsol_model_max/'
reject mixed_witness c15 cnf_transformation 's/sk1(X0,X1,X2)/sk0(X0,X1,X2)/'
reject lost_constraint c13 cnf_transformation 's/~ (model_max(X0,X1,X3)) | //'

reject wrong_resolvent p91 resolution 's/summation(X3)/summation(X2)/'
reject reused_parent p91 resolution 's/c11, c6/c11, c11/'
reject forward_reference p230 resolution 's/p229, p194/p229, p231/'
reject wrong_substitution p143 resolution 's/summation(sk3)/summation(sk4)/'
reject lost_guard p1053 resolution 's/~ (spl2) | //'
reject changed_guard p1068 resolution 's/~ (spl0)/spl0/'
reject changed_pivot p842 resolution 's/p469, p258/p469, p253/'
reject invalid_evaluation p492 evaluation 's/p491, /p490, /'
reject residual_sign p2851 evaluation 's/~ (spl20)/spl20/'
reject unrelated_theory p1097 evaluation 's/theory(arithmetic)/theory(equality)/'

# Exercise each superposition, including signed contexts and duplicate residuals.
reject wrong_side p61 superposition 's/summation(X0)/summation(X1)/'
reject missing_side p53 superposition 's/X0 = X1 | //'
reject nested_ground p193 superposition 's/summation(sk3)/summation(sk4)/'
reject positive_guard p200 superposition 's/~ (spl38)/spl38/'
reject context_order p60 superposition 's/model_max(X0,X1,X2)/model_max(X1,X0,X2)/'
reject negative_relation p2411 superposition 's/~ (ub(sk3,sk4,sk3))/ub(sk3,sk4,sk3)/'
reject changed_argument p2412 superposition 's/ub(sk3,sk4,sk4)/ub(sk3,sk4,sk3)/'
reject strict_context p3805 superposition 's/\$less(sk3,sk3)/$less(sk3,sk4)/'
reject wrong_factor p3817 superposition 's/\$less(sk4,sk3)/$less(sk3,sk4)/'

reject equality_sign p229 arithmetic_tautology 's/ != sk5/ = sk5/'
reject equality_endpoint p229 arithmetic_tautology 's/ != sk5/ != sk4/'
reject asymmetric_sign p373 arithmetic_tautology 's/~ (\$less(sk4,sk3))/$less(sk4,sk3)/'
reject nested_endpoint p1005 arithmetic_tautology 's/sk2(sk3,sk4,sk5)/sk2(sk3,sk4,sk3)/'
reject broken_chain p1050 arithmetic_tautology 's/summation(sk4)/summation(sk3)/'
reject order_sign p2575 arithmetic_tautology 's/~ (\$less(sk5,summation(sk4)))/$less(sk5,summation(sk4))/'
reject different_max p3807 arithmetic_tautology 's/max(sk3,sk4) !=/max(sk4,sk3) !=/'

reject stale_definition sdef36 introduced 's/\[spl36\]/[spl20]/'
reject component_guard p194 avatar_component_clause 's/~ (spl65)/spl65/'
reject quantified_component p469 avatar_component_clause 's/summation(sk3)/summation(sk4)/'
reject component_sign p469 avatar_component_clause 's/~ (\$less(X0,sk5))/$less(X0,sk5)/'
reject reversed_implication p469 avatar_component_clause 's/~ (spl146)/spl146/'
reject unrelated_component ssp1 avatar_split_clause 's/p24,/p194,/'
reject negative_coverage ssp1 avatar_split_clause 's/spl0 |/~ (spl0) |/'
reject omitted_definition ssp165 avatar_split_clause 's/, sdef146//'
reject invalid_join ssp165 avatar_split_clause 's/sdef146/sdef65/'
reject reused_definition ssp38 avatar_split_clause 's/sdef34, sdef36/sdef34, sdef34/'
reject inherited_guard ssp1239 avatar_split_clause 's/~ (spl80)/spl80/'
reject missing_branch sct38 avatar_contradiction_clause 's/~ (spl20) | //'
reject unrelated_branch sct500 avatar_contradiction_clause 's/\[p3809\]/[p3808]/'
reject omitted_split sat_ref avatar_sat_refutation 's/ssp0, //'
reject omitted_conflict sat_ref avatar_sat_refutation 's/, sct500//'
reject duplicate_conflict sat_ref avatar_sat_refutation 's/sct500/sct388/'
reject non_branch_parent sat_ref avatar_sat_refutation 's/sct500/p3809/'
reject nonempty_final sat_ref avatar_sat_refutation 's/\$false/spl65/'
reject unsupported_final sat_ref unsupported 's/avatar_sat_refutation/unsupported/'

sed 's/\$lesseq(summation(Z),N)/$lesseq(N,summation(Z))/' "$input" >"$stage/input"
if cmp -s "$input" "$stage/input"; then
  echo 'changed_original: mutation did not change the input' >&2
  exit 1
fi
cp "$stage/original.p" "$stage/changed_original.p"
check changed_original Unknown f5 file UNKNOWN
printf 'native typed NUM860_1 replay: 276 valid steps, %s negative controls\n' \
  "$(grep -l '^% SZS status Unknown ' "$stage"/*.log | wc -l | tr -d ' ')"
