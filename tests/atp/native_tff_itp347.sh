#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/itp347
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$fixture/proof" > "$stage/$1.proof"
  ! cmp -s "$fixture/proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 156 records' "$stage/target.check"
for id in p715 p703 p702; do
  grep -Fq "step=$id rule=function_definition_unfolding verdict=VALID" "$stage/target.check"
done
reject inverse '/^cnf(p715,/s/to_nat\$/from_nat$/'
reject altered '/^cnf(p715,/s/ = / != /'
reject fresh '/^cnf(p715,/s/X0/X1/'
reject tag '/^cnf(c1280,/s/tag_sort9/tag_sort3/'
reject wrong_parent '/^cnf(p715,/s/c1197/c69/'
reject wrong_input '/^cnf(p715,/s/c1280/c1251/'
reject alias '/^cnf(p715,/s/c1197/c1280/'
reject missing '/^cnf(p715,/s/, c1197//'
reject ground '/^cnf(p703,/s/to_nat\$/of_nat$/'
reject argument '/^cnf(p702,/s/least\$/to_nat$/'
reject rule '/^cnf(p702,/s/function_definition_unfolding/definition_folding/'
reject conflict '/^cnf(sat_ref,/s/, sct90//'
sed '/^tff(axiom654,/,/^$/s/ = / != /' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown
