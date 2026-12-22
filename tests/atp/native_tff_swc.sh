#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/swc-leaves
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=20
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2 why=$3
  timeout 26 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.log" ||
     ! grep -Fq "$why" "$stage/$name.log"; then
    tail -10 "$stage/$name.log"
    return 1
  fi
  printf '%s %s\n' "$name" "$status"
}
reject() {
  local name=$1 step=$2 expr=$3
  sed "$expr" "$fixture/swc.p" > "$stage/$name.p"
  ! cmp -s "$stage/$name.p" "$fixture/swc.p" || exit 1
  check "$name" Unknown "step=$step "
  grep -E "step=$step .*verdict=UNKNOWN" "$stage/$name.log"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/swc.p" "$stage/original.p"
check original VerifiedGood 'step=p91231 rule=evaluation verdict=VALID'
test "$(grep -c 'typed step=.*verdict=VALID' "$stage/original.log")" = 118
reject bad_identity f21 '/^tff(f21,/s/\$sum(Y,Z)/$sum(X,Z)/'
reject wrong_guard p99 '/^tff(p99,/s/\$less(0,X0)/$less(0,X1)/'
reject wrong_source f0 '/^tff(f0,/s/formula_1)/formula_12)/'
reject missing_parent p1466_f0 '/^tff(p1466_f0,/s/p99, p86/p86/'
reject guard_endpoint p1466_f0 '/^tff(p1466_f0,/s/\$sum(X0,-1)/$sum(X0,1)/'
reject coefficient p1467 '/^tff(p1467,/s/\$product(3,/$product(4,/'
reject false_instance p100 '/^tff(p100,/s/v0(1,/v0(0,/'
reject numeric_fold p1515 '/^tff(p1515,/s/u0(0,/u0(1,/'
reject no_theory p1617_f0 '/^tff(p1617_f0,/s/, theory(arithmetic)//'
reject wrong_witness f15_sk '/^tff(f15_sk,/s/small(sk0)/small(0)/'
reject changed_ground p91230_f0 '/^tff(p91230_f0,/s/\$product(3,/$product(4,/'
reject mixed_instance p91230_f2 '/^tff(p91230_f2,/s/\$sum(2,/$sum(4,/'
reject unsupported p91231 '/^tff(p91231,/s/inference(evaluation,/inference(unsupported,/'
reject missing_attribution p91231 '/^tff(p91231,/s/, theory(arithmetic)//'
sed 's/\$greatereq(C,0)/$greatereq(C,1)/' "$fixture/input" > "$stage/input"
cp "$fixture/swc.p" "$stage/changed.p"
check changed Unknown 'step=f15 rule=file verdict=UNKNOWN'
