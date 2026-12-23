#!/usr/bin/env bash
# The supplied ARI749_1 pair contains input and proof.p.
set -euo pipefail

checker=$1
pair=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/ARI749_1}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=12
check() {
  timeout 16 "$checker" --check --szs "$stage/proof.p" > "$stage/$1.log" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.log" || { tail -12 "$stage/$1.log"; exit 1; }
}
reject() {
  sed -e "$3" "$pair/$2" > "$stage/$2"
  if cmp -s "$stage/$2" "$pair/$2"; then
    echo "$1 control did not change $2"
    exit 1
  fi
  check "$1" 'Unknown|VerifiedBad'
  cp "$pair/$2" "$stage/$2"
}

cp "$pair/input" "$stage/input"
cp "$pair/proof.p" "$stage/proof.p"
check original VerifiedGood
grep -q 'sorted integer order verified: 310 originals, 30 records' "$stage/original.log"
reject binder proof.p '/^tff(f179,/s/Z:\$int/Z:c_type/'
reject monotonicity proof.p '/^tff(f179,/s/\$sum(Y,Z)/$sum(X,Z)/'
reject offset proof.p '/^tff(f179,/s/\$sum(Y,Z)/$sum(Y,0)/'
reject inequality proof.p '/^tff(f180,/s/\$less(X,Y)/$less(Y,X)/'
reject discrete proof.p '/^tff(f180,/s/\$sum(X,1)/$sum(X,-1)/'
reject reverse proof.p '/^tff(f170,/s/\$less(Y,X)/$less(X,Y)/'
reject sign proof.p '/^tff(f170,/s/~ //'
reject sum proof.p '/^tff(f196,/s/-2,1/-3,1/'
reject wrong_zero proof.p '/^tff(f198,/s/= 0/= 1/'
reject source proof.p '/^tff(f47,/s/formula_48/formula_49/'
reject direct proof.p "/^tff(f49,/s/inference(theory_normalization, .*file(.*formula_50)\\])/file('input', formula_50)/"
reject substitution proof.p '/^tff(f49,/s/,0))/,1))/'
reject axiom input '/^tff(formula_50,/,/^$/s/,0))/,1))/'
reject original input '/^tff(formula_46,/,/^$/s/= 0/= 1/'
reject symbol input '/^tff(int_of_tag,/,/^$/s/c_sorted/undeclared_sort/'
reject capture input '/^tff(formula_48,/,/^$/s/= pointer(A__questionmark_t1u0_81)/= A__questionmark_v_0_21/'
reject clause proof.p '/^tff(c77,/s/X2,X3/X3,X2/'
reject pivot proof.p '/^tff(p6737,/s/c75, p6736/p6736, p6736/'
reject hypothesis proof.p '/^tff(p6738,/s/-2,X0/X0,X0/'
reject theory proof.p '/^tff(p6739,/s/theory(arithmetic)/theory(equality)/'
reject conclusion proof.p '/^tff(p6739,/s/\$false/$true/'
reject unsupported proof.p '/^tff(p6739,/s/inference(evaluation,/inference(unsupported,/'
echo 'strict integer order and sorted witness controls passed'
