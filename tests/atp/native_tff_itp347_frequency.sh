#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/itp347
cp "$fixture/input" "$stage/input"
cp "$fixture/frequency" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$fixture/frequency" > "$stage/$1.proof"
  ! cmp -s "$fixture/frequency" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 196 records' "$stage/target.check"
for id in p619 p533 p534; do
  grep -Fq "step=$id rule=function_definition_unfolding verdict=VALID" "$stage/target.check"
done
reject repeated '/^cnf(p619,/s/(X1))/(X0))/'
reject body '/^cnf(p619,/s/from_nat\$a/from_nat$/'
reject head '/^cnf(p619,/s/to_nat\$/tag_sort3/'
reject wrong_parent '/^cnf(p619,/s/c69/c576/'
reject missing '/^cnf(p619,/s/, c69//'
reject changed_predicate '/^cnf(p619,/s/less\$a/less_eq$/'
reject changed_side '/^cnf(p533,/s/of_nat\$/to_nat$/'
reject changed_sign '/^cnf(p534,/s/ != / = /'
reject conflict '/^cnf(sat_ref,/s/, sct[0-9]*//g'
sed '/^tff(axiom30,/,/^$/s/ = / != /' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown
