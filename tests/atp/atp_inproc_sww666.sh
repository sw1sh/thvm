#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww666/input
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=15,avatar=1,sac=0,lrs=1,sp=1,spb=3,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=30,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,smt=1,tha=1,awr=1:1

run() {
  THVM_TPTP_LANE="$cfg,vavatar=1,acc=0,tfa_fsine=1/2/0/0,smt_fun=$2" timeout 14 "$solver" --proof --wall=9 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
}
run disabled 5
grep -q '^% SZS status Timeout ' "$stage/disabled.out"
run enabled 6
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model arithmetic conflict:' "$stage/enabled.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" > "$stage/enabled.p"

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.log"
}

check enabled VerifiedGood
grep -Fq 'problem_formulas=52 problem_declarations=41 problem_unread=0' "$stage/enabled.log"
grep -Fq 'step=f16_pd rule=unused_predicate_definition_removal verdict=VALID' "$stage/enabled.log"
grep -Fq 'step=f16_sk rule=skolemisation verdict=VALID' "$stage/enabled.log"
reject() {
  local name=$1 id=$2 edit=$3
  sed -e "/^[a-z]*($id,/!b" -e "$edit" "$stage/enabled.p" > "$stage/$name.p"
  if cmp -s "$stage/enabled.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}
reject swapped f16_pd 's/range2(A,N)/range2(N,A)/'
reject source f16_pd 's/\[f16\]/[f15]/'
reject sign f16_pd 's/~(int_less(I,int_0))/(int_less(I,int_0))/'
reject status f16_pd 's/status(thm)/status(esa)/'
reject nnf f16_nnf 's/range2(A,N)/range2(N,A)/'
reject tuple f16_sk 's/sk2(A,N)/sk2(N,A)/g'
reject witness f15_sk 's/sk0(A,N)/sk1(A,N)/'
grep -Fq 'erased TFF verified: 105 records' "$stage/enabled.log"
grep -Fq 'final conflict checked: 7 clauses over 6 names' "$stage/enabled.log"
for id in p781 p795 p851; do
  grep -Fq "step=$id rule=arithmetic_tautology verdict=VALID" "$stage/enabled.log"
done
reject lower p781 's/),int_0/),int_1/'
reject read p795 's/t2tb(sk2(sk16,int_10))/t2tb(sk2(sk16,int_9))/'
reject upper p781 's/)))),int_10/)))),int_9/'
reject offset p795 's/t2tb(int_9)/t2tb(int_8)/'
reject array p851 's/t2tb1(sk16)/t2tb1(sk15)/'
reject duplicate p851 's/!= int_9/!= int_3/'
reject out_of_range p781 's/!= int_9/!= int_10/'
reject index p851 's/sk0(sk16,int_10) = sk1/sk1(sk16,int_10) = sk1/'
reject invalid_sort p851 's/sk0(sk16,int_10)/sk16/g'
reject attribution p851 's/theory(arithmetic)/theory(equality)/'
reject resolution p782 's/p781, p598/p781, p602/'
for id in 60 291 302 306; do
  reject "missing_$id" sat_ref "s/ssp$id, //"
done
for id in 148 149 158; do
  reject "missing_$id" sat_ref "s/, sct$id//"
done
original() {
  local name=$1 edit=$2
  sed "$edit" "$fixture" > "$stage/input"
  if cmp -s "$fixture" "$stage/input"; then
    echo "Missing input mutation $name" >&2
    return 1
  fi
  cp "$stage/enabled.p" "$stage/$name.p"
  check "$name" Unknown
}
original cell 's/t2tb(0))) = 9/t2tb(0))) = 3/'
original goal 's/range2(A9,10)/range2(A9,9)/'
original bound '/^tff(range_def,axiom,/,/^$/s/\$lesseq(0,I)/$lesseq(1,I)/'
cp "$fixture" "$stage/input"
echo 'SWW666_2 range and injectivity replay passed'
