#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
stage=$scratch
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0
fixture=$root/tests/atp/data/tfa/smt-index.p
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}
# A fresh proof must replay; the altered ones are copies of a saved proof.
fresh() {
  mv "$stage/enabled.proof" "$stage/fresh.proof"
  THVM_PROOFCHECK_STEPS=1 check fresh VerifiedGood 'verified: '
  cp "$root/tests/atp/data/tfa/smt-$1.proof" "$stage/enabled.proof"
}
cp "$fixture" "$stage/input"
run ordinary ''
run recent ,smt_fun=1
run mixed ,smt_fun=2
cmp "$stage/ordinary.search" "$stage/recent.search"
cmp "$stage/ordinary.search" "$stage/mixed.search"
grep -q '^% SZS status Timeout ' "$stage/ordinary.out"
run enabled ,smt_fun=3
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'model arithmetic conflict: step=2 ' "$stage/enabled.search"
fresh index
check enabled VerifiedGood 'erased TFF verified: 50 records'
for id in p32 p33 p37 sat_ref; do
  grep -Eq "erased TFF step=$id rule=.*verdict=VALID" "$stage/enabled.check"
done

reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^[a-z]*($step,/!b" -e "$edit" "$stage/enabled.proof" > "$stage/$name.proof"
  if cmp -s "$stage/enabled.proof" "$stage/$name.proof"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  if [ "$name" = theory ]; then
    check "$name" Unknown 'erased TFF structure refused'
  else
    local refused=${4:-$step}
    check "$name" Unknown "step=$refused rule="
    grep -Eq "step=$refused rule=.*verdict=UNKNOWN" "$stage/$name.check"
  fi
}
reject alias p32 's/y != x/y = x/'
reject guard p32 's/ | ~spl2//'
reject first p33 's/(a,m)/(a,i)/'
reject value p33 's/y = x/y != x/'
reject index p33 's/m != i/m = i/'
reject theory p33 's/theory(equality)/theory(arithmetic)/'
reject upper p37 's/int_less(i,t)/int_less(m,t)/'
reject lower p37 's/int_less(i,m)/int_less(m,i)/'
reject offset p37 's/int_1/int_2/'
reject bound p37 's/t != int_sum/i != int_sum/'
reject polarity p37 's/m = i/m != i/'
reject missing p37 's/int_less(i,m) | //'
reject array_index p37 's/int_less(i,/int_less(a,/g;s/m = i/m = a/'
reject pivot p36 's/p32/p14/'
reject final sat_ref 's/, sct8//'
reject source sat_ref 's/ssp2, //'
cp "$stage/enabled.proof" "$stage/changed.proof"
sed 's/sum(m,1)/sum(m,2)/' "$fixture" > "$stage/input"
check changed Unknown 'erased TFF source refused: f4'
run wider ,smt_fun=3
grep -q '^% SZS status Timeout ' "$stage/wider.out"
cp "$fixture" "$stage/input"
echo 'Mixed array index replay passed, 50 records and 17 refusals'

fixture=$root/tests/atp/data/tfa/smt-witness.p
stage=$scratch/witness
mkdir "$stage"
cp "$fixture" "$stage/input"
run witness_off ''
run declared ,smt_fun=3
cmp "$stage/witness_off.search" "$stage/declared.search"
grep -q '^% SZS status Timeout ' "$stage/declared.out"
run enabled ,smt_fun=4
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'model arithmetic conflict: step=6 ' "$stage/enabled.search"
fresh witness
check enabled VerifiedGood 'erased TFF verified: 47 records'
reject witness_upper p37 's/int_less(sk0,t)/int_less(m,t)/'
reject witness_lower p37 's/int_less(sk0,m)/int_less(m,sk0)/'
reject witness_offset p37 's/int_1/int_2/'
reject witness_array p37 's/sk0/a/g'
reject witness_endpoint p37 's/!= t/!= x/'
reject witness_pivot p33 's/m != sk0/m = sk0/'
reject witness_final sat_ref 's/, sct8//'
cp "$stage/enabled.proof" "$stage/changed.proof"
sed 's/sum(m,1)/sum(m,2)/' "$fixture" > "$stage/input"
check changed Unknown 'erased TFF source refused: f3'
run wider ,smt_fun=4
grep -q '^% SZS status Timeout ' "$stage/wider.out"
cp "$fixture" "$stage/input"
echo 'Mixed Skolem index replay passed, 47 records and 8 refusals'

fixture=$root/tests/atp/data/tfa/smt-definitions.p
stage=$scratch/definitions
mkdir "$stage"
cp "$fixture" "$stage/input"
run definitions_off ,vpp.tgt=1
run definitions_old ,vpp.tgt=1,smt_fun=3
cmp "$stage/definitions_off.search" "$stage/definitions_old.search"
grep -q '^% SZS status Timeout ' "$stage/definitions_old.out"
run enabled ,vpp.tgt=1,smt_fun=4
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'int_sum(sF0,int_1) = sF2' "$stage/enabled.search"
fresh definitions
check enabled VerifiedGood 'erased TFF verified: 64 records'
reject array_witness p51 's/sk1/sk0/g'
reject array_argument vppi0 's/mid(b)/mid(sk0)/' p51
reject wrong_successor vppi2 's/int_1/int_2/' p32
reject missing_definition p32 's/, vppi0//'
reject wrong_index p47 's/sF0 != sk1/sF0 = sk1/'
reject missing_split sat_ref 's/ssp20, //'
reject missing_conflict sat_ref 's/, sct11//'
cp "$stage/enabled.proof" "$stage/changed.proof"
sed 's/sum(mid(b),1)/sum(mid(b),2)/' "$fixture" > "$stage/input"
check changed Unknown 'erased TFF source refused: f2'
run wider ,vpp.tgt=1,smt_fun=4
grep -q '^% SZS status Timeout ' "$stage/wider.out"
echo 'Mixed definition replay passed, 64 records and 8 refusals'
