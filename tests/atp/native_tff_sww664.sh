#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww664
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
grep -Fq 'erased TFF verified: 175 records' "$stage/target.check"
reject commutative '/^fof(f80,/s/int_sum(Y,X)/int_sum(Y,Y)/'
reject involution '/^fof(f85,/s/= X,/= int_0,/'
reject distribute '/^fof(f84,/s/int_neg(Y)/Y/'
reject associative '/^fof(f81,/s/int_sum(Y,Z)/int_sum(Y,Y)/'
reject inverse '/^fof(f83,/s/int_0/int_1/'
reject open '/^fof(f84,/s/\[X,Y\]/[X]/'
reject malformed '/^fof(f81,/s/theory_axiom, \[\]/theory_axiom, [extra]/'
reject theory '/^fof(f85,/s/theory_axiom/unsupported/'
reject role '/^fof(f80,/s/, axiom,/, plain,/'
reject source '/^fof(f71,/s/int_neg(Left)/int_neg(Right)/'
reject substitution '/^cnf(p335,/s/int_neg(X0),X1/int_neg(X0),X0/'
reject conflict '/^cnf(sat_ref,/s/, sct[0-9]*//g'
grep -Fq 'erased TFF simple evaluation bijection=2' "$stage/target.check"
grep -Fq 'named CNF parent=f71_sk name=def0 arity=4 clauses=10' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 7 clauses over 6 names' "$stage/target.check"
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/target.check")" = 175
sed '/^fof(f84,/s/\([XY]\)/R\1/g' "$fixture/proof" > "$stage/renamed.proof"
check renamed VerifiedGood
reject exists '/^fof(f85,/s/! /? /'
reject extra '/^fof(f85,/s/\[\]))/[]), extra)/'
reject foreign '/^fof(f83,/s/int_0/int/'
reject missing '/^fof(f83,/d'
reject wrong_parent '/^cnf(p335,/s/c126, c125/c126, c126/'
reject false_less '/^cnf(p391,/s/int_less(int_0,int_0)/int_less(int_0,int_1)/'
reject eval '/^cnf(p1328,/s/t2tb(X1)/t2tb(int_0)/'
reject guard '/^cnf(p3542,/s/ | ~spl11//'
reject first_branch '/^cnf(sat_ref,/s/, sct[0-9]*//'
reject unsupported '/^cnf(p3542,/s/inference(evaluation/inference(unrecognized/'
reject skolem '/^fof(f71_sk,/s/sk4(Z,Z1,Z2,Z3)/sk4(Z,Z1,Z3,Z2)/'
reject name '/^cnf(c89,/s/def0(X0,X1,X2,X3)/def0(X0,X0,X2,X3)/'
reject mixed "/^fof(f71,/s/file('input', phase1_inversion)/inference(theory_normalization, [status(thm)], [file('input', phase1_inversion)])/"
original() {
  sed "$2" "$fixture/input" > "$stage/input"
  ! cmp -s "$fixture/input" "$stage/input" || exit 1
  cp "$fixture/proof" "$stage/$1.proof"
  check "$1" Unknown
}
original no_integer_inverse '/^tff(bridgeL,/,/^$/d'
original no_map_inverse '/^tff(bridgeR1,/,/^$/d'
original no_array_inverse '/^tff(bridgeL2,/,/^$/d'
original changed_empty '/^tff(sum_def_empty,/,/^$/s/= 0/= 1/'
original changed_phase '/^tff(phase1_inversion,/,/^$/s/difference(Right,Left)/difference(Left,Right)/'
original changed_goal '/^tff(wP_parameter_downsweep,/,/^$/s/difference(Right,Left)/difference(Left,Right)/'
original wrong_sort '/^tff(t2tb1,/,/^$/s/map_int_int > uni/array_int > uni/'
