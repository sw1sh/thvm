#!/usr/bin/env bash
# Cancel a closed integer offset under one clause-wide variable renaming.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/decrement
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
grep -Fq 'erased TFF verified: 14 records' "$stage/original.log"
grep -Fq 'step=d rule=cancellation verdict=VALID' "$stage/original.log"
change alpha VerifiedGood '' '/^cnf(d,/s/X0/Z/g'
change commuted VerifiedGood 's/\$sum(count(U),-1)/$sum(-1,count(U))/' \
  's/int_sum(count(U),int_m1)/int_sum(int_m1,count(U))/g;s/int_sum(count(X0),int_m1)/int_sum(int_m1,count(X0))/g'
change second VerifiedGood 's/),0)/),1)/;s/count(c),1/count(c),2/' \
  's/),int_0)/),int_1)/g;s/count(c),int_1/count(c),int_2/g;s/count(X0),int_1/count(X0),int_2/g'
change disequality VerifiedGood \
  's/~\$less(\$sum(count(U),-1),0)/0 != $sum(count(U),-1)/;s/~\$less(count(c),1)/count(c) != 1/' \
  's/~int_less(int_sum(count(U),int_m1),int_0)/int_0 != int_sum(count(U),int_m1)/g;s/~int_less(int_sum(count(X0),int_m1),int_0)/int_0 != int_sum(count(X0),int_m1)/g;s/~int_less(count(X0),int_1)/count(X0) != int_1/g;s/~int_less(count(c),int_1)/count(c) != int_1/g;s/int_less(count(c),int_1)/count(c) = int_1/g'
# Change every downstream occurrence, keeping the final resolution valid.
change offset Unknown 's/count(c),1/count(c),2/' \
  's/count(c),int_1/count(c),int_2/g;s/count(X0),int_1/count(X0),int_2/g'
change decrement Unknown 's/count(U),-1/count(U),-2/' 's/int_m1/int_m2/g'
change increment Unknown 's/count(U),-1/count(U),1/' 's/int_m1/int_1/g'
change wrong_operation Unknown 's/\$sum/$product/' 's/int_sum/int_product/g'
change unchanged Unknown '' '/^cnf(d,/s/count(X0),int_1/int_sum(count(X0),int_m1),int_0/'
change original_only Unknown 's/count(U),-1/count(U),1/' ''
change wrong_sort Unknown 's/collection > \$int/collection > $real/' ''
change wrong_argument Unknown 's/count: collection/count: $int/' ''
change alias Unknown '1a\
tff(extra,type,int_m1: $int).
' ''
change numeral Unknown '' '/^cnf(d,/s/int_1/int_01/'
change direction Unknown '' '/^cnf(d,/s/count(X0),int_1/int_1,count(X0)/'
change sign Unknown '' '/^cnf(d,/s/~int_less/int_less/'
change flip_guard Unknown '' '/^cnf(d,/s/~mem/mem/'
change drop_guard Unknown '' '/^cnf(d,/s/ | ~mem(X1,X0)//'
change duplicate_guard Unknown '' '/^cnf(d,/s/~mem(X1,X0)/~mem(X1,X0) | ~mem(X1,X0)/'
change collapse Unknown '' '/^cnf(d,/s/X1/X0/g'
change free Unknown '' '/^cnf(d,/s/count(X0)/count(X2)/'
change specialize Unknown '' '/^cnf(d,/s/count(X0)/count(c)/'
change theory Unknown '' '/^cnf(d,/s/, theory(arithmetic)//'
change wrong_theory Unknown '' '/^cnf(d,/s/theory(arithmetic)/theory(equality)/'
change parent Unknown '' '/^cnf(d,/s/\[c0,/[f0,/'
change extra Unknown '' '/^cnf(d,/s/\[c0,/[c0, c0,/'
change role Unknown '' '/^cnf(d,/s/plain/axiom/'
change status Unknown '' '/^cnf(d,/s/status(thm)/status(esa)/'
change rule Unknown '' '/^cnf(d,/s/cancellation/unknown_cancellation/'
change attribution Unknown '' '/^fof(f0,/s/, bound)/, here)/'
change close Unknown '' '/^cnf(done,/s/r1/c0/'
