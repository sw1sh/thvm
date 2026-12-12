#!/usr/bin/env bash
# Usage: tests/atp/native_tff_sww609.sh [CHECKER [INPUT PROOF]]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
fixture=$root/tests/atp/data/tfa/native_replay/sww609
checker=${1:-$root/bin/FindProof}
input=${2:-$fixture/input}
proof=${3:-$fixture/proof.p}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2
  local log=$stage/$name.log
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    echo "$name expected $status" >&2
    tail -10 "$log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^[a-z]*($step,/!b" -e "$edit" "$stage/original.p" >"$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}

cp "$input" "$stage/input"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$proof" >"$stage/original.p"
check original VerifiedGood
grep -Fq 'problem_formulas=30 problem_declarations=21 problem_unread=0' "$stage/original.log"
grep -Fq 'erased TFF verified: 158 records' "$stage/original.log"
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/original.log")" = 158
grep -Fq 'erased TFF AVATAR final conflict checked: 26 clauses over 25 names' "$stage/original.log"

reject order p259 's/~int_less(sk2/int_less(sk2/'
reject add p265 's/int_sum(sF0,sk2)/int_sum(sk0,sk2)/'
reject zero p285 's/sk2 !=/sk2 =/'
reject factor p312 's/int_2/int_m1/'
reject square p439 's/int_product(sk2,sk2)/int_product(sk2,sk1)/'
reject mean p439 's/int_product(sk1,int_2)/int_product(sk1,int_1)/'
reject coefficient p451 's/int_product(sF0,sk2)/int_product(sF0,sk1)/'
reject unsupported p451 's/arithmetic_tautology/unchecked/'
reject evaluation p191 's/sF1/sk0/'
reject witness f18_sk 's/sk2/sk1/'
reject binder f11_sk 's/div1(X,Y)/div1(Y,X)/'
reject negate f18_neg 's/int_3/int_2/'
reject attribution_input f5 's/div_bound/abs_def/'
reject reused vppi0 's/\[sF0\]/[sk0]/'
reject cycle vppi4 's/int_product(sk2,sk2)/int_product(sF4,sk2)/'
reject recursive vppi3 's/int_product(int_2,sk2)/int_product(sF6,sk2)/'
reject body vppi4 's/int_product(sk2,sk2)/int_product(sk1,sk2)/'
reject fold p127 's/, vppi5//'
reject folded p103 's/sF6/sF5/'
reject copy p71 's/\[vppi0\]/[vppi1]/'
reject pivot p446 's/, p77/, p93/'
reject guard p446 's/ | ~spl34//'
sed '/^cnf(ssp91,/s/p242/p241/' "$stage/original.p" >"$stage/opposite.p"
check opposite VerifiedGood
reject component ssp91 's/p242/p25/'
reject branch ssp158 's/sdef163/sdef98/'
reject split ssp157 's/~spl120 | //'
reject conflict sct79 's/ | ~spl98//'
reject arithmetic sat_ref 's/, sct79//'
reject final sat_ref 's/, sct81//'
reject attribution sat_ref 's/ssp158/p433/'

cp "$stage/original.p" "$stage/changed_axiom.p"
sed 's/abs1(\$product(div1(X,Y),Y))/abs1(\$product(div1(Y,X),Y))/' "$input" >"$stage/input"
! cmp -s "$stage/input" "$input" || exit 1
check changed_axiom Unknown
cp "$stage/original.p" "$stage/changed_goal.p"
sed 's/\$lesseq(X,3)/$lesseq(X,2)/' "$input" >"$stage/input"
! cmp -s "$stage/input" "$input" || exit 1
check changed_goal Unknown
echo "SWW609_2 strict replay passed, 158 records and 31 negative controls"
