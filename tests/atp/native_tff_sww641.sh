#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww641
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
grep -Fq 'erased TFF verified: 212 records' "$stage/target.check"
grep -Fq 'step=p343 rule=evaluation verdict=VALID' "$stage/target.check"
reject different 's/int_less(sk4,sk4)/int_less(sk4,sk6)/g'
reject wrong_sort 's/int_less(sk4,sk4)/int_less(sk7,sk7)/g'
reject missing_guard '/^cnf(p343,/s/ | ~spl1//'
reject changed_guard '/^cnf(p343,/s/~spl1/~spl49/'
reject parent '/^cnf(p343,/s/p222/sdef1/'
reject theory '/^cnf(p343,/s/theory(arithmetic)/theory(equality)/'
reject missing_theory '/^cnf(p343,/s/, theory(arithmetic)//'
reject unsupported '/^cnf(p343,/s/evaluation/unsupported/'
reject unfold_arg '/^cnf(p66,/s/t2tb(X0)/t2tb(X1)/'
reject unfold_guard '/^cnf(p66,/s/~int_less(X0,X1)/int_less(X0,X1)/'
reject unfold_alias '/^cnf(p66,/s/\[c102, c85\]/[c102, c102]/'
reject unfold_source '/^cnf(c85,/s/t2tb(X2)/t2tb(X1)/'
reject unfold_rule '/^cnf(p66,/s/function_definition_unfolding/definition_folding/'
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/target.check")" = 212
grep -Fq 'step=p66 rule=function_definition_unfolding verdict=VALID' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 4 clauses over 3 names' "$stage/target.check"
for n in different wrong_sort; do
  grep -Fq 'step=p343 rule=evaluation verdict=UNKNOWN' "$stage/$n.check"
done
for n in unfold_arg unfold_guard unfold_alias; do
  grep -Fq 'step=p66 rule=function_definition_unfolding verdict=UNKNOWN' "$stage/$n.check"
done
reject original_record '/^fof(f64,/s/t2tb(I)/t2tb(int_1)/'
reject offset '/^cnf(p336_f2,/s/sF30/sF31/'
reject recurrence '/^cnf(p850,/s/sF21/sF20/'
reject equation '/^cnf(p854,/s/sF21/sF20/'
reject extensionality '/^fof(f11,/s/tag_string2(S2)/tag_string2(S1)/'
reject dropped_tag '/^cnf(p528_f0,/s/tag_string2(sF40)/sF40/'
reject changed_pivot '/^cnf(p528_f0,/s/p340, c15/p340, p340/'
reject contradiction '/^cnf(p878,/s/ | ~spl49//'
reject first_split '/^cnf(sat_ref,/s/ssp30, //'
reject second_split '/^cnf(sat_ref,/s/ssp37, //'
reject conflict '/^cnf(sat_ref,/s/, sct13//'
reject joint '/^cnf(sat_ref,/s/, sct101//'
reject branch '/^cnf(ssp37,/s/sdef1, //'
reject polarity '/^cnf(p222,/s/int_less/~int_less/'
reject role '/^cnf(p343,/s/, plain,/, axiom,/'
sed 's/get(A,int,elts(A,A1),t2tb(I))/get(A,int,elts(A,A1),t2tb(1))/' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown

cp "$fixture/input" "$stage/input"
cp "$fixture/sorted" "$stage/sorted.proof"
check sorted VerifiedGood
grep -Fq 'erased TFF verified: 216 records' "$stage/sorted.check"
grep -Fq 'step=p521_f0 rule=polynomial_evaluation verdict=VALID' "$stage/sorted.check"
grep -Fq 'step=p280 rule=polynomial_evaluation verdict=VALID' "$stage/sorted.check"
bad_swap() {
  sed "$2" "$fixture/sorted" > "$stage/$1.proof"
  ! cmp -s "$fixture/sorted" "$stage/$1.proof" || exit 1
  check "$1" Unknown
  grep -Fq "step=$3 rule=polynomial_evaluation verdict=UNKNOWN" "$stage/$1.check"
}
bad_swap witness '/^cnf(p521_f0,/s/int_1,sk6/int_1,sk4/' p521_f0
bad_swap sign '/^cnf(p521_f0,/s/(infix_eqeq1/(~infix_eqeq1/' p521_f0
bad_swap product '/^cnf(p521_f0,/s/int_sum/int_product/' p521_f0
bad_swap unit '/^cnf(p521_f0,/s/int_1,sk6/int_2,sk6/' p521_f0
bad_swap sibling '/^cnf(p521_f0,/s/sF33/sF37/' p521_f0
bad_swap assumption '/^cnf(p521_f0,/s/ | ~spl50//' p521_f0
bad_swap noop '/^cnf(p521_f0,/s/int_1,sk6/sk6,int_1/' p521_f0
bad_swap variable '/^cnf(p280,/s/int_1,X0/int_1,X1/' p280
bad_swap constant '/^cnf(p280,/s/int_1,X0/int_0,X0/' p280
bad_swap comparison '/^cnf(p280,/s/~int_less(X0,X1)/~int_less(X1,X0)/' p280
bad_swap context '/^cnf(p280,/s/t2tb(X0)/t2tb(X1)/' p280
bad_swap symbol '/^cnf(p280,/s/int_sum/int_product/' p280
