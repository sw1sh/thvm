#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/gve
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1
cp "$fixture.p" "$stage/input"

check() {
  local name=$1 status=$2 step=$3
  timeout 14 "$checker" --check --szs "$stage/$name.tstp" >"$stage/$name.log" 2>&1
  grep -q "^% SZS status $status " "$stage/$name.log"
  grep -Fq "PCDBG typed step=$step" "$stage/$name.log"
}

cp "$fixture.tstp" "$stage/good.tstp"
check good VerifiedGood 'eliminate rule=gaussian_variable_elimination verdict=VALID'

sed '/^tff(eliminate,/,/theory(arithmetic)/s/\$uminus(1)/\$uminus(2)/g' \
  "$fixture.tstp" >"$stage/witness.tstp"
check witness Unknown 'eliminate rule=gaussian_variable_elimination verdict=UNKNOWN'

sed 's/,theory(arithmetic)//' "$fixture.tstp" >"$stage/unattributed.tstp"
check unattributed Unknown 'eliminate rule=gaussian_variable_elimination verdict=UNKNOWN'

sed 's/\$sum(X,1)/\$sum(X,2)/' "$fixture.p" >"$stage/input"
cp "$fixture.tstp" "$stage/changed_antecedent.tstp"
check changed_antecedent Unknown 'schema_leaf rule=file verdict=UNKNOWN'

sed 's/\$sum(T,1)/\$sum(T,2)/' "$fixture.tstp" >"$stage/changed_coefficient.tstp"
check changed_coefficient Unknown 'eliminate rule=gaussian_variable_elimination verdict=UNKNOWN'

sed 's/f(c) !=/f(c) =/' "$fixture.p" >"$stage/input"
sed 's/f(c) !=/f(c) =/' "$fixture.tstp" >"$stage/positive_pivot.tstp"
check positive_pivot Unknown 'eliminate rule=gaussian_variable_elimination verdict=UNKNOWN'

echo 'native typed Gaussian variable elimination: ok'
