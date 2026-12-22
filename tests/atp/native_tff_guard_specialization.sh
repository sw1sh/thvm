#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-superpose
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.log"
  grep -Fq "$3" "$stage/$1.log"
}
reject() {
  sed "$3" "$stage/valid.p" > "$stage/$1.p"
  check "$1" Unknown "step=$2 verdict=UNKNOWN"
}
cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/valid.p"
check valid VerifiedGood 'step=p64 rule=superposition verdict=VALID'
grep -Fq 'step=p65 rule=evaluation verdict=VALID' "$stage/valid.log"
reject numeral 'p64 rule=superposition' '/^tff(p64,/s/less(1,0)/less(2,0)/'
reject offset 'p64 rule=superposition' '/^tff(p64,/s/sum(X0,1)/sum(X0,2)/'
reject dropped 'p64 rule=superposition' '/^tff(p64,/s/\$less(1,0) | //'
reject sign 'p64 rule=superposition' '/^tff(p64,/s/\$less(1,0)/~ $less(1,0)/'
reject rhs 'p64 rule=superposition' '/^tff(p64,/s/X0),X1)/X0),X0)/'
reject merged 'p64 rule=superposition' '/^tff(p64,/s/X1,/X0,/g'
reject source 'p64 rule=superposition' '/^tff(p64,/s/c11, c12/c8, c12/'
reject retained 'p65 rule=evaluation' '/^tff(p65,/s/less(X0,0)/less(1,0)/'
reject residual 'p65 rule=evaluation' '/^tff(p65,/s/less(X0,0)/less(X0,1)/'
reject product 'p65 rule=evaluation' '/^tff(p65,/s/X0),X1)/X0),X0)/'
reject theory 'p65 rule=evaluation' '/^tff(p65,/s/theory(arithmetic)/c11/'
sed '/^tff(power_1,/{n;s/power1(X,1)/power1(X,2)/;}' "$fixture/input" > "$stage/input"
cp "$stage/valid.p" "$stage/changed.p"
check changed Unknown 'step=f10 rule=file verdict=UNKNOWN'
echo 'native typed guarded specialization: ok'
