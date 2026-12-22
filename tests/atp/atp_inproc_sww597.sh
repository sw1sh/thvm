#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww597/input
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=15,avatar=1,sac=0,lrs=1,sp=1,spb=3,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=30,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,smt=1,tha=1,awr=1:1

run() {
  THVM_TPTP_LANE="$cfg,vavatar=1,acc=0,tfa_fsine=1/2/0/0,smt_fun=$2" timeout 14 "$solver" --proof --wall=9 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
}
run disabled 4
grep -q '^% SZS status Timeout ' "$stage/disabled.out"
run enabled 5
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model arithmetic conflict:' "$stage/enabled.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" > "$stage/enabled.p"

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.log"
}

check enabled VerifiedGood
grep -Fq 'problem_formulas=75 problem_declarations=56 problem_unread=0' "$stage/enabled.log"
grep -Fq 'erased TFF cited inputs=6 of 75' "$stage/enabled.log"
grep -Fq 'erased TFF verified: 101 records' "$stage/enabled.log"
grep -Fq 'final conflict checked: 11 clauses over 10 names' "$stage/enabled.log"
for id in f25 f23 f23_sk f25_sk p180 p204 p237 p242 p244 p245 p249 sat_ref; do
  grep -Eq "step=$id rule=.*verdict=VALID" "$stage/enabled.log"
done

reject() {
  local name=$1 id=$2 edit=$3
  sed -e "/^[a-z]*($id,/!b" -e "$edit" "$stage/enabled.p" > "$stage/$name.p"
  if cmp -s "$stage/enabled.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}
reject hybrid f25 's/\[A,A1\] : (/[A,A1] : ((tag_map_int_color(A1) = A1) => (/;s/, file/), file/'
reject tag f23 's/tag_color(C)/C/'
reject changed_role f25 's/conjecture/axiom/'
reject wrong_source f8 's/get_def/monochrome_def/'
reject tuple f23_sk 's/sk2(A,I,J,C)/sk2(A,J,I,C)/g'
reject witness f25_sk 's/sk9 = int_sum/sk8 = int_sum/'
reject projection p180 's/= t2tb3(X1)/= t2tb3(X0)/'
reject read p204 's/ != white/ = white/'
reject missing_guard p237 's/ | ~spl52//'
reject congruence p242 's/t2tb(sk6)/t2tb(sk7)/'
reject assumption p244 's/ | ~spl30//'
reject upper p245 's/sk9 != int_sum/sk8 != int_sum/'
reject offset p245 's/int_1/int_2/'
reject wrong_sort p245 's/sk6/sk8/g'
reject pivot p249 's/p248, p244/p248, p242/'
reject first_branch sat_ref 's/, sct22//'
reject last_branch sat_ref 's/, sct27//'
for id in 18 30 32 34 40 44 46 52 56; do
  reject "missing_$id" sat_ref "s/ssp$id, //"
done
grep -q 'source refused: f25' "$stage/hybrid.log"
grep -q 'source refused: f23' "$stage/tag.log"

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
original goal 's/I1 = \$sum(I,1)/I1 = $sum(I,2)/'
original bridge 's/t2tb1(tb2t1(J)) = J/t2tb1(tb2t1(J)) != J/'
original definition 's/get(A,int,elts(A,A1),t2tb(I))/get(A,int,elts(A,A1),t2tb(1))/'
original unused_sort 's/tb2t3(t2tb3(I)) = I/tb2t3(t2tb3(I)) = white/'
grep -q 'input refused: an equation between sorts' "$stage/unused_sort.log"
cp "$fixture" "$stage/input"
echo 'SWW597_2 Dutch flag strict replay passed'
