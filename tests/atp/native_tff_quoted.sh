#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-trees
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}

# Rename one nonmonotone sort and one constructor in the SWW602_2 proof.
# The tag index counts all nonmonotone sorts in their discovery order.
sed -E "s/(^|[^[:alnum:]_])node1([^[:alnum:]_]|$)/\\1'node:(Tree*Tree)>Tree'\\2/g;
        s/(^|[^[:alnum:]_])tree1([^[:alnum:]_]|$)/\\1'Tree[Int,Int]'\\2/g;
        s/tff\\('Tree\\[Int,Int\\]',type/tff('Tree',type/" "$fixture/input" > "$stage/quoted.input"
sed -E "s/(^|[^[:alnum:]_])node1([^[:alnum:]_]|$)/\\1'node:(Tree*Tree)>Tree'\\2/g;
        s/tag_tree1/tag_sort4/g" "$fixture/proof.p" > "$stage/quoted.p"
cp "$stage/quoted.input" "$stage/input"
check quoted VerifiedGood
grep -Fq 'erased TFF sort=Tree[Int,Int] tag=tag_sort4' "$stage/quoted.log"
grep -Fq 'erased TFF verified: 116 records' "$stage/quoted.log"

reject() {
  local name=$1 edit=$2 file=${3:-p}
  cp "$stage/quoted.input" "$stage/input"
  cp "$stage/quoted.p" "$stage/$name.p"
  local dest="$stage/$name.p"
  if [ "$file" = input ]; then
    dest=$stage/input
  fi
  sed "$edit" "$stage/quoted.$file" > "$dest"
  if cmp -s "$stage/quoted.$file" "$dest"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}

reject fresh 's/tag_sort4/tag_sort1/g'
reject body '/^fof(f109,/s/(X1,X2)/(X2,X1)/'
reject symbol '/^fof(f62,/s/node:/node2:/'
reject declaration 's/node:/node2:/' input
reject sort "/empty1: /s/'Tree\[Int,Int\]'/uni/" input
reject collision "s/'Tree',type/'uni',type/" input
reject tag "s/'Tree',type/'tag_sort4',type/" input
reject arithmetic "s/'Tree',type/'int_minus:foo',type/" input
reject wide "s/'Tree',type/'wide:foo',type/" input
reject curried "s/'Tree',type/'ap2:foo',type/" input
reject space "s/'Tree',type/'Tree name',type/" input

cp "$root/tests/atp/data/tfa/array-read.p" "$stage/input"
export THVM_TPTP_LANE=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0
timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/array.out" 2> "$stage/array.trace"
grep -q '^% SZS status Theorem ' "$stage/array.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/array.out" > "$stage/array.p"
grep -Fq "sk_A: 'Array[Int,Int]'" "$stage/array.p"
grep -Fq "A: 'Array[Int,Int]'" "$stage/array.p"
check array VerifiedGood
grep -Fq 'proof_formulas=18 proof_declarations=4 proof_unread=0 problem_formulas=5 problem_declarations=4 problem_unread=0' "$stage/array.log"
test "$(grep -c "typed step=.*verdict=VALID" "$stage/array.log")" = 18
sed '/^tff(tv2,/s/bind(I, sk_I), bind(J, sk_J)/bind(J, sk_J), bind(I, sk_I)/' "$stage/array.p" > "$stage/permuted.p"
! cmp -s "$stage/array.p" "$stage/permuted.p" || exit 1
check permuted VerifiedGood

reject_array() {
  local name=$1 step=$2 edit=$3
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/array.p" > "$stage/$name.p"
  if cmp -s "$stage/$name.p" "$stage/array.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [ "$step" != sk_A_type ] && [ "$step" != sk_E_type ] && [ "$name" != unbound ]; then
    grep -Eq "typed step=$step rule=.*verdict=UNKNOWN" "$stage/$name.log"
  fi
}
reject_array sort_decl sk_A_type "s/'Array\[Int,Int\]'/\$int/"
reject_array wrong_sort tv0 "s/A: 'Array\[Int,Int\]'/A: \$int/"
reject_array collision_sk sk_E_type 's/sk_E:/sk_A:/'
reject_array unknown_symbol tv0 's/select:/selec:/'
reject_array unbound tv1 's/(A, I, 0)/(B, I, 0)/'
reject_array wrong_skolem tv2 's/bind(A, sk_A)/bind(A, sk_I)/'
reject_array reused tv2 's/bind(J, sk_J)/bind(J, sk_I)/'
reject_array wrong_order tv2 's/sk_I != sk_J/sk_I != sk_E/'
reject_array missing_bind tv2 's/, bind(A, sk_A)//'
reject_array wrong_weight tv3 's/h1:-1/h1:1/'
reject_array wrong_scale tv3 's/], 1, \$fot/], 2, $fot/'
reject_array wrong_side tv3 's/\$fot(sk_A)/$fot(sk_I)/'
reject_array wrong_alias tv3 's/e1, h3/e1, h4/'
reject_array wrong_ref tv3 's/g1, h4/g3, h4/'
reject_array quoted_ref tv3 "s/g1, h4/'g1', h4/"
reject_array wrong_context tv3 's/const:/store:/'
reject_array wrong_final tv3 's/identity(g3)/identity(g2)/'
reject_array missing_end tv3 's/, identity(g3)//'
reject_array duplicate_ref tv3 's/g2, h2/g2, h3/'
reject_array wrong_status tv3 's/tautology/definition/'
reject_array unknown_rule tv3 's/congruence/unchecked/'
reject_array wrong_polarity tv3 's/sk_A !=/sk_A =/'
reject_array wrong_file tv4 's/formula_001/formula_002/'
reject_array wrong_instance tv6 's/bind(J, sk_J)/bind(J, sk_I)/'
reject_array wrong_value tv6 's/bind(E, 0)/bind(E, 1)/'
reject_array wrong_var tv6 's/bind(A, sk_A)/bind(A, sk_E)/'
reject_array unknown_inference tv6 's/instantiation/unrecognized/'
reject_array swapped tv10 's/bind(I, sk_J)/bind(I, sk_E)/'
reject_array missing_pivot tv17 's/, tv16//'
reject_array missing_final tv17 's/tv16/tv12/'
cp "$stage/array.p" "$stage/altered.p"
sed 's/( I != J )/( I = J )/' "$root/tests/atp/data/tfa/array-read.p" >"$stage/input"
check altered Unknown
grep -Fq 'typed step=tv4 rule=file verdict=UNKNOWN' "$stage/altered.log"
cp "$root/tests/atp/data/tfa/array-read.p" "$stage/input"
echo 'Quoted signature and array replay passed, 116 and 18 records, 42 refusals'
