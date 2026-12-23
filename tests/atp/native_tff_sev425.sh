#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sev425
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
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/target.check")" = 251
grep -Fq 'erased TFF verified: 251 records' "$stage/target.check"
reject flipped '/^fof(f2,/s/subset(A,B) =>/subset(A,B) <=/'
reject altered_set '/^fof(f2,/s/member(X,B)/member(X,A)/'
reject missing_witness_guard '/^fof(f0,/s/(tag_element(X) = X) => //'
reject changed_tag '/^fof(f1,/s/tag_element(X)/tag_element(A)/'
reject changed_equality '/^fof(f5,/s/int_0/int_1/'
reject unsupported '/^cnf(p690,/s/evaluation/unsupported/'
reject coefficient '/^cnf(p4014,/s/int_3/int_2/'
reject missing_branch '/^cnf(p4014,/s/ | ~spl32//'
reject tautology '/^cnf(p4021,/s/int_3/int_2/'
reject conflict '/^cnf(sat_ref,/s/, sct302//'
sed '/^tff(subset,axiom,/,/^$/s/member(X,B)/member(X,A)/' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown

fixture=$root/tests/atp/data/tfa/native_replay/sev424
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/other.proof"
check other VerifiedGood
grep -Fq 'erased TFF verified: 238 records' "$stage/other.check"
grep -Fq 'AVATAR final conflict checked: 19 clauses over 18 names' "$stage/other.check"
reject wrong_subset '/^fof(f2,/s/subset(A,B)/subset(B,A)/'
reject altered_sum '/^cnf(p3673,/s/int_2/int_1/'
reject wrong_theory '/^cnf(p3673,/s/theory(arithmetic)/theory(equality)/'
reject lost_branch '/^cnf(p3696,/s/ | ~spl30//'
reject missing_conflict '/^cnf(sat_ref,/s/, sct[0-9]*//g'
cp "$root/tests/atp/data/tfa/native_replay/sev425/input" "$stage/input"
check other Unknown
