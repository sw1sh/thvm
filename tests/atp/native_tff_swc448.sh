#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/swc448
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2 step=$3 rule=$4 verdict=$5
  local log=$stage/$name.log
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log" ||
     ! grep -Fq "typed step=$step rule=$rule verdict=$verdict" "$log"; then
    printf '%s: expected %s at %s (%s)\n' "$name" "$status" "$step" "$rule" >&2
    tail -10 "$log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$fixture/proof.p" >"$stage/$name.p"
  if cmp -s "$fixture/proof.p" "$stage/$name.p"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown "$step" "$rule" UNKNOWN
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood p4734 evaluation VALID
grep -Fq 'typed proof_formulas=53 proof_declarations=1 proof_unread=0 problem_formulas=8 problem_declarations=7 problem_unread=0' "$stage/original.log"
test "$(grep -c 'typed step=.*verdict=VALID' "$stage/original.log")" = 53

# Superposition must carry the guards for the same reached recursive argument.
reject first_offset p80_f0 superposition 's/\$sum(X0,-1)/$sum(X0,-2)/'
reject first_variable p80_f0 superposition 's/f0(X1)/f0(X0)/'
reject nested_offset p352_f0 superposition 's/\$sum(\$sum(X0,-1),-1)/$sum($sum(X0,-1),-2)/'
reject nested_missing_guard p352_f0 superposition 's/~ (\$less(0,\$sum(X0,-1))) | //'
reject wrong_demodulated_offset p352 demodulation 's/\$sum(-1,\$sum(X0,-1))/$sum(-2,$sum(X0,-1))/'
reject wrong_demodulation_parent p352 demodulation 's/\[p352_f0, c14\]/[p352_f0, c27]/'

reject normalized_constant f5 theory_normalization 's/\$sum(small(X),1)/$sum(small(X),2)/'
reject normalized_source f5 theory_normalization 's/formula_6/formula_5/'
reject associative_variable p99 superposition 's/\$sum(1,X1)/$sum(1,X0)/'
reject associative_parent p99 superposition 's/\[p83, c15\]/[p83, c14]/'
reject wrong_cancellation p439_f0 superposition 's/\$uminus(1)/$uminus(2)/'
reject wrong_cancellation_result p439_f0 superposition 's/\$sum(small(X0),0)/$sum(small(X0),1)/'
reject changed_application p440 evaluation 's/= small(X0)/= v0(X0)/'
reject changed_evaluation_constant p440 evaluation 's/\$sum(-1,u0(2,X0))/$sum(-2,u0(2,X0))/'

reject changed_ground_guard p4733 superposition 's/\$sum(-1,\$sum(2,-1))/$sum(-2,$sum(2,-1))/'
reject changed_ground_conclusion p4733 superposition 's/\$sum(87,\$product(100,sk0))/$sum(88,$product(100,sk0))/'
reject uncited_empty_clause p4734 evaluation 's/\[p4733, theory(arithmetic)\]/[]/'
reject missing_empty_clause_parent p4734 evaluation 's/p4733, //'
reject wrong_empty_clause_parent p4734 evaluation 's/p4733, /p4671, /'
reject wrong_empty_clause_theory p4734 evaluation 's/theory(arithmetic)/theory(equality)/'

sed 's/\$difference(v0(X),1)/$difference(v0(X),2)/' "$fixture/input" >"$stage/input"
if cmp -s "$fixture/input" "$stage/input"; then
  printf 'changed_original: mutation did not change the input\n' >&2
  exit 1
fi
cp "$fixture/proof.p" "$stage/changed_original.p"
check changed_original Unknown f5 theory_normalization UNKNOWN

# Make the last premise an input so that an earlier rejection cannot mask
# failure to check a true disjunct in the final evaluation.
direct() {
  local name=$1 clause=$2
  printf 'tff(f,type,f:$int).\ntff(a,axiom,(%s)).\n' "$clause" >"$stage/input"
  cat >"$stage/$name.p" <<EOF
tff(p,axiom,($clause),file('input',a)).
tff(end,plain,\$false,inference(evaluation,[status(thm)],[p,theory(arithmetic)])).
EOF
  check "$name" "$3" end evaluation "$4"
}
direct all_false '$less(2,2) | ~ $less(1,2) | $sum(1,f) != $sum(f,1)' VerifiedGood VALID
direct true_first '$less(1,2) | ~ $less(1,2) | $sum(1,f) != $sum(f,1)' Unknown UNKNOWN
direct true_second '$less(2,2) | ~ $less(2,2) | $sum(1,f) != $sum(f,1)' Unknown UNKNOWN
direct true_last '$less(2,2) | ~ $less(1,2) | $sum(1,f) != $sum(f,2)' Unknown UNKNOWN

echo 'native typed SWC448_1 replay: 53 valid steps, 21 negative controls and four isolated evaluations'
