#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-bool-arguments
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/proof.p" >"$stage/check.log" 2>&1
  grep -q "^% SZS status $1 " "$stage/check.log"
}

cp "$fixture/proof.p" "$stage/proof.p"
cp "$fixture/input" "$stage/input"
printf '\nthf(extra,axiom,((~) @ $false)).\n' >>"$stage/input"
check VerifiedGood
grep -Fq 'THF original index records=5 declarations=3 formulas=2' "$stage/check.log"

cp "$fixture/input" "$stage/input"
printf '\nthf(k_type,type,k: ($o > $o) > $o).\nthf(extra,axiom,(k @ (~))).\n' >>"$stage/input"
check Unknown
grep -Fq 'connective as a term in the original profile' "$stage/check.log"

cp "$fixture/input" "$stage/input"
printf '\nthf(extra,axiom,(! [X:$i] : ((~) @ X))).\n' >>"$stage/input"
check Unknown
grep -Fq 'THF original index refused:' "$stage/check.log"

cp "$fixture/input" "$stage/input"
printf '\nthf(extra,axiom,((&) @ $true @ $true)).\n' >>"$stage/input"
check Unknown
grep -Fq 'connective as a term in the original profile' "$stage/check.log"

echo 'strict THF applied negation in indexed originals: ok'
