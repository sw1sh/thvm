#!/usr/bin/env bash
# Usage: bash native_tff_mixed_unit.sh [CHECKER [INPUT PROOF]]
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/mixed-unit
input=${2:-$fixture/input}
proof=${3:-$fixture/proof.p}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
}
change() {
  local name=$1 status=$2 edit=$3
  sed "$edit" "$proof" > "$stage/$name.p"
  if cmp -s "$proof" "$stage/$name.p"; then
    echo "Missing proof mutation $name" >&2
    return 1
  fi
  check "$name" "$status"
}
reject() {
  change "$1" Unknown "$2"
}
reject_input() {
  sed "$2" "$input" > "$stage/input"
  if cmp -s "$input" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    return 1
  fi
  cp "$proof" "$stage/$1.p"
  check "$1" Unknown
}

cp "$input" "$stage/input"
cp "$proof" "$stage/original.p"
check original VerifiedGood
grep -Fq 'typed proof_formulas=12 proof_declarations=2 proof_unread=0 problem_formulas=3 problem_declarations=8 problem_unread=0' "$stage/original.check"
grep -Fq 'typed step=tv11 rule=resolution verdict=VALID' "$stage/original.check"
grep -Fq 'typed mixed unit verified' "$stage/original.check"
change bound_order VerifiedGood '/^tff(tv5,/s/bind(E, sk_E), bind(T, sk_T)/bind(T, sk_T), bind(E, sk_E)/'
change resolution_order VerifiedGood 's/\[tv5, tv9\]/[tv9, tv5]/;s/\[tv10, tv2\]/[tv2, tv10]/'
change fresh VerifiedGood 's/sk_E/fresh_event/g;s/sk_T/fresh_time/g'

reject variable_reference "s/^tff(tv10,/tff('S',/;s/\[tv10, tv2\]/[S, tv2]/"
reject number_reference "s/^tff(tv10,/tff('42',/;s/\[tv10, tv2\]/[42, tv2]/"
reject escaped_witness "/^tff(sk_E_type,/s/sk_E:/'s\\\\k_E':/"
reject witness_sort '/^tff(sk_E_type,/s/: event/: fluent/'
reject duplicate_witness_type '/^tff(sk_T_type,/s/sk_T:/sk_E:/'
reject missing_witness_type '/^tff(sk_T_type,/d'
reject witness_collision 's/sk_E/filling/g'
reject forged_goal '/^tff(tv0,/s/, goal)/, release)/'
reject neg_role '/^tff(tv1,/s/negated_conjecture, ~/plain, ~/'
reject neg_source '/^tff(tv1,/s/\[tv0\]/[tv1]/'
reject witness_role '/^tff(tv2,/s/, plain,/, axiom,/'
reject witness_status '/^tff(tv2,/s/status(esa)/status(thm)/'
reject witness_source '/^tff(tv2,/s/\[tv1\]/[tv0]/'
reject witness_names '/^tff(tv2,/s/\[sk_E, sk_T\]/[sk_E, sk_E]/'
reject malformed_name '/^tff(tv2,/s/new_symbols(skolem/new_symbols(naming/'
reject missing_witness '/^tff(tv2,/s/, bind(T, sk_T)//'
reject duplicate_witness '/^tff(tv2,/s/bind(T, sk_T)/bind(E, sk_T)/'
reject witness_function '/^tff(tv2,/s/bind(T, sk_T)/bind(T, witness(filling, sk_E))/'
reject changed_witness '/^tff(tv2,/s/at_time(sk_T)/at_time(witness(filling, sk_E))/'
reject swapped_arguments '/^tff(tv3,/s/witness(F, E)/witness(E, F)/'
reject dropped_residual '/^tff(tv4,/s/ | ~ releases(E, F, at_time(T))//'
reject changed_variable '/^tff(tv4,/s/witness(F, E)/witness(filling, E)/'
reject bad_role '/^tff(tv5,/s/, plain,/, axiom,/'
reject missing_binding '/^tff(tv5,/s/, bind(F, filling)//'
reject repeated_binding '/^tff(tv5,/s/bind(F, filling)/bind(E, filling)/'
reject wrong_sort '/^tff(tv5,/s/bind(E, sk_E)/bind(E, sk_T)/'
reject same_sort '/^tff(tv5,/s/bind(T, sk_T)/bind(T, witness(filling, sk_E))/'
reject free_argument '/^tff(tv8,/s/bind(Y, witness(filling, sk_E))/bind(Y, witness(filling, X))/'
reject missing_argument '/^tff(tv8,/s/bind(Y, witness(filling, sk_E))/bind(Y, witness(filling))/'
reject nested_sort '/^tff(tv8,/s/bind(Y, witness(filling, sk_E))/bind(Y, witness(sk_E, filling))/'
reject alternate_value '/^tff(tv8,/s/bind(Y, witness(filling, sk_E))/bind(Y, sk_T)/'
reject symmetric_sign '/^tff(tv9,/s/ != / = /'
reject symmetric_term '/^tff(tv9,/s/waterLevel(witness(filling, sk_E))/waterLevel(sk_T)/'
reject wrong_parent '/^tff(tv9,/s/\[tv8\]/[tv5]/'
reject unsupported_rule '/^tff(tv9,/s/clausify/untrusted_rule/'
reject wrong_pivot '/^tff(tv10,/s/\[tv5, tv9\]/[tv5, tv2]/'
reject residual_sign '/^tff(tv10,/s/~ releases/releases/'
reject altered_endpoint '/^tff(tv10,/s/at_time(sk_T)/at_time(witness(filling, sk_E))/'
reject same_unit '/^tff(tv11,/s/\[tv10, tv2\]/[tv10, tv10]/'
reject extra_parent '/^tff(tv11,/s/\[tv10, tv2\]/[tv10, tv2, tv8]/'
reject bad_final_role '/^tff(tv11,/s/, plain,/, negated_conjecture,/'
reject bad_final_status '/^tff(tv11,/s/status(thm)/status(esa)/'
reject final_wrong_unit '/^tff(tv11,/s/\[tv10, tv2\]/[tv10, tv9]/'
reject nonempty_final '/^tff(tv11,/s/\$false/releases(sk_E, filling, at_time(sk_T))/'
reject no_refutation '/^tff(tv11,/d'
reject_input changed_original 's/filling != waterLevel(Y)/filling = waterLevel(Y)/'
reject_input changed_signature 's/witness:(fluent\*event)/witness:(event*fluent)/'
reject_input changed_goal '/^tff(goal,/s/at_time(T)/at_time(0)/'
