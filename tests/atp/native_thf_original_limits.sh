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

make_input() {
  cat "$fixture/input"
  awk -v records="$1" -v lines="$2" 'BEGIN {
    for (j = 0; j < lines; j++) print "% Padding keeps original type and formula records unchanged."
    for (j = 0; j < records; j++) printf "thf(added_%d,type,unused_%d:$i).\n", j, j
  }'
}

cp "$fixture/proof.p" "$stage/proof.p"
make_input 80 350 >"$stage/input"
check VerifiedGood
grep -Fq 'THF original index records=84 declarations=83 formulas=1' "$stage/check.log"
grep -Fq 'THF native replay verified: 41 records' "$stage/check.log"

make_input 100 350 >"$stage/input"
check Unknown
grep -Fq 'THF original index records=104 declarations=103 formulas=1' "$stage/check.log"
grep -Fq 'THF original exceeds the replay profile record bound' "$stage/check.log"

make_input 385 350 >"$stage/input"
check Unknown
grep -Fq 'too many original records' "$stage/check.log"

make_input 80 1800 >"$stage/input"
check Unknown
grep -Fq 'THF original index refused: original document too large' "$stage/check.log"

make_input 80 350 >"$stage/input"
printf '\nthf(poly_type,type,poly: !>[A:$tType]: (A > A)).\n' >>"$stage/input"
check Unknown
grep -Fq 'polymorphism in the original profile' "$stage/check.log"

nested_axiom() {
  awk -v depth="$1" 'BEGIN {
    printf "thf(nested_input,axiom,"
    for (j = 0; j < depth; j++) printf "("
    printf "$true"
    for (j = 0; j < depth; j++) printf ")"
    print ")."
  }'
}

make_input 80 350 >"$stage/input"
nested_axiom 140 >>"$stage/input"
check VerifiedGood
grep -Fq 'THF original index records=85 declarations=83 formulas=2' "$stage/check.log"

make_input 80 350 >"$stage/input"
nested_axiom 164 >>"$stage/input"
check Unknown
grep -Fq 'nesting too deep' "$stage/check.log"

cp "$fixture/input" "$stage/input"
nested_axiom 140 >>"$stage/input"
check Unknown
grep -Fq 'nesting too deep' "$stage/check.log"

echo 'strict standalone THF original limits: ok'
