#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-power
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2 detail=$3
  local log=$stage/$name.log
  timeout 14 "$checker" --check --szs "$stage/proof.p" >"$log" 2>&1
  if ! grep -Fxq "% SZS status $status for proof.p" "$log" || ! grep -Fq "$detail" "$log"; then
    cat "$log" >&2
    return 1
  fi
  printf '%s %s\n' "$name" "$status"
}

reject() {
  sed "$3" "$fixture/proof.p" >"$stage/proof.p"
  check "$1" Unknown "step=$2 verdict=UNKNOWN"
}

cp "$fixture/"{input,proof.p} "$stage"
check original VerifiedGood 'step=f3_nnf rule=nnf_transformation verdict=VALID'
grep -Fq 'step=f3_sk rule=skolemisation verdict=VALID' "$stage/original.log"
grep -Fq 'step=f4_sk rule=skolemisation verdict=VALID' "$stage/original.log"

reject wrong_polarity 'f3_nnf rule=nnf_transformation' '/^tff(f3_nnf,/s/X0 != power1/X0 = power1/'
reject wrong_quantifier 'f3_nnf rule=nnf_transformation' '/^tff(f3_nnf,/s/? \[X1/! [X1/'
reject wrong_binder 'f3_sk rule=skolemisation' '/^tff(f3_sk,/s/bind(X1,/bind(X0,/'
reject captured_dependency 'f3_sk rule=skolemisation' '/^tff(f3_sk,/s/sk0(X0)/sk0(X1)/g'
reject ground_dependency 'f3_sk rule=skolemisation' '/^tff(f3_sk,/s/sk0(X0)/sk0(0)/g'
reject inconsistent_witness 'f3_sk rule=skolemisation' '/^tff(f3_sk,/s/sk0(X0)/sk0(0)/'
reject missing_guard 'c6 rule=cnf_transformation' '/^tff(c6,/s/~ (is_power_of_21(X0)) | //'
reject guard_sign 'c5 rule=cnf_transformation' '/^tff(c5,/s/~ (is_power_of_21(X0))/is_power_of_21(X0)/'
reject mixed_clause 'c5 rule=cnf_transformation' '/^tff(c5,/s/X0 = power1(2,sk0(X0))/X0 = power1(2,X0)/'
reject fundep 'c6 rule=cnf_transformation' '/^tff(c6,/s/sk0(X0)/sk0(0)/'
reject sibling 'c6 rule=cnf_transformation' '/^tff(c6,/s/X0:\$int/X0:$int,X1:$int/; /^tff(c6,/s/sk0(X0)/sk0(X1)/'
reject merged 'c1 rule=cnf_transformation' '/^tff(c1,/s/,X1:\$int//; /^tff(c1,/s/X1/X0/g'
reject bad_permutation 'p113 rule=resolution' '/^tff(p113,/s/0 = sk0/1 = sk0/'
reject bad_lemma 'p107 rule=arithmetic_tautology' '/^tff(p107,/s/1 !=/2 !=/'

sed '/^tff(proof_witness_0,/s/\$int>\$int/$int/' "$fixture/proof.p" >"$stage/proof.p"
check wrong_arity Unknown 'step=p112 verdict=UNKNOWN reason=clause or type'
sed '/^tff(proof_witness_1,/s/sk1:\$int/sk1:$int>$int/' "$fixture/proof.p" >"$stage/proof.p"
check wrong_constant Unknown 'step=p107 verdict=UNKNOWN reason=clause or type'
sed '/^tff(proof_witness_0,/d' "$fixture/proof.p" >"$stage/proof.p"
check missing_type Unknown 'step=p112 verdict=UNKNOWN reason=clause or type'

cp "$fixture/proof.p" "$stage/proof.p"
printf '%s\n' 'tff(occupied_witness,type,sk0:$int>$int).' >>"$stage/input"
check nonfresh Unknown 'step=f3_sk rule=skolemisation verdict=UNKNOWN'

echo 'native typed dependent Skolem function: ok'
