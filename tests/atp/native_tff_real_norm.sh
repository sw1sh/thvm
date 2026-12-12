#!/usr/bin/env bash
# Real comparisons retain their sign under normalization, including negated goals.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/real-norm
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fx "% SZS status $2 for $1.p" "$stage/$1.log" || { tail -8 "$stage/$1.log"; exit 1; }
}
change() {
  local name=$1 status=$2 input=$3 proof=$4
  sed "$input" "$fixture/input" > "$stage/input"
  sed "$proof" "$fixture/proof.p" > "$stage/$name.p"
  if [[ -n $input ]] && cmp -s "$stage/input" "$fixture/input"; then
    echo "Missing input mutation $name" >&2
    exit 1
  fi
  if [[ -n $proof ]] && cmp -s "$stage/$name.p" "$fixture/proof.p"; then
    echo "Missing proof mutation $name" >&2
    exit 1
  fi
  check "$name" "$status"
}
change original VerifiedGood '' ''
grep -Fq 'erased TFF verified: 15 records' "$stage/original.log"
change alpha VerifiedGood '' '/^cnf(n0,/s/X0/Z/g'
change original_bound Unknown 's/\$less(X,Y)/$less(Y,X)/' ''
change original_goal Unknown 's/\$less(c,d)/$less(d,c)/' ''
change sort Unknown 's/c: \$real/c: $int/' ''
change rational Unknown 's/\$real/\$rat/g' ''
change collision Unknown '1a\
tff(extra,type,real_sum: ($real * $real) > $real).
' ''
change swap Unknown '' '/^cnf(n2,/s/real_sum(d,real_neg(c))/real_sum(c,real_neg(d))/'
change positive Unknown '' '/^cnf(n0,/s/real_less/~real_less/'
change negative Unknown '' '/^cnf(n2,/s/~real_less/real_less/'
change gap Unknown '' '/^cnf(n2,/s/~real_less(real_0,real_sum(d,real_neg(c)))/real_less(real_0,real_sum(real_sum(c,real_1),real_neg(d)))/'
change wrong_zero Unknown '' 's/real_0/c/g'
change wrong_head Unknown '' 's/real_sum/real_product/g'
change wrong_lhs Unknown '' 's/real_neg(c)/real_neg(d)/g;/^cnf(n0,/s/real_neg(X1)/real_neg(X0)/'
change side Unknown '' '/^cnf(n0,/s/p(X1,X0)/p(X0,X1)/'
change drop Unknown '' '/^cnf(n0,/s/ | p(X1,X0)//'
change collapse Unknown '' '/^cnf(n0,/s/X1/X0/g'
change parent Unknown '' '/^cnf(n2,/s/\[c2,/[c1,/'
change extra Unknown '' '/^cnf(n2,/s/\[c2,/[c2, c1,/'
change theory Unknown '' '/^cnf(n0,/s/, theory(arithmetic)//'
change rule Unknown '' '/^cnf(n2,/s/inequality_normalization/mystery/'
change role Unknown '' '/^cnf(n2,/s/plain/axiom/'
change final Unknown '' '/^cnf(done,/s/n2/c2/'
