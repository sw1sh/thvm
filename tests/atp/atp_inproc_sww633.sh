#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
cp "$root/tests/atp/data/tfa/native_replay/sww633/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:select=11,avatar=1,sac=0,lrs=0,sp=1,spb=2,s2a=0,slsq=0,sup=1,discount=1,cnf=2,nm=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,smt=1,tha=1,awr=1:1,tfa_fsine=3/2/0/0,vavatar=1,acc=0

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 14 "$solver" --proof --wall=9 "$stage/input" >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" >"$stage/$name.search"
}

run ordinary ''
run recent ,smt_fun=1
cmp "$stage/ordinary.search" "$stage/recent.search"
grep -q '^% SZS status Timeout ' "$stage/recent.out"
run enabled ,smt_fun=2
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" >"$stage/enabled.p"
erased enabled.p erased/sww633.proof
test "$(grep -c 'inference(theory_tautology_sat_conflict' "$stage/enabled.p")" = 2
test "$(grep -c 'inference(arithmetic_tautology' "$stage/enabled.p")" = 10

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}
check enabled VerifiedGood
grep -Fq 'erased TFF Boolean search nodes=7' "$stage/enabled.log"
grep -Fq 'erased TFF AVATAR final conflict checked: 54 clauses over 51 names' "$stage/enabled.log"
grep -Fq 'problem_formulas=33 problem_declarations=19 problem_unread=0' "$stage/enabled.log"
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/enabled.log")" = 342

reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^[a-z]*($step,/!b" -e "$edit" "$stage/enabled.p" >"$stage/$name.p"
  if cmp -s "$stage/enabled.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [ "$name" = attribution ]; then
    grep -Fq 'erased TFF structure refused' "$stage/$name.log"
  else
    grep -Eq "step=$step rule=.*verdict=UNKNOWN" "$stage/$name.log"
  fi
}
reject quotient p269 's/int_2,sF0/int_1,sF0/'
reject lower p269 's/int_m2,sF1/int_m2,sF0/'
reject positive p304 's/int_less(int_0,sF0)/int_less(int_1,sF0)/'
reject gap p488 's/sF1,int_1/sF1,int_0/'
reject product p1921 's/int_2/int_m2/'
reject strict p1924 's/int_1/int_0/'
reject division p2707 's/div(sF1,int_2)/div(sF1,int_1)/'
reject doubled p3523 's/sF0,sF0/sF0,sF1/'
reject zero p7092 's/int_0 !=/int_m2 !=/'
reject successor p8060 's/int_1/int_2/'
reject upper p8060 's/sF1,int_2/sF1,int_3/'
reject remainder p8060 's/int_0,sF1/int_0,sF0/'
reject polarity p8060 's/ = sk1/ != sk1/'
reject even p8076 's/int_0/int_1/'
reject power p7143 's/power(sk0,sk1)/power(sk1,sk1)/'
reject equality p8072 's/sF3 = sF5/sF3 != sF5/'
reject attribution p7143 's/theory(equality)/theory(arithmetic)/'
reject negative p197 's/int_m2/int_m1/'
reject missing p197 's/ | ~spl46//'
reject false_guard p7014 's/ | ~spl516//'
reject factor p5152 's/sF5/sF4/'
reject closed p7159 's/int_0/int_1/'
reject exponent p349 's/X0,int_1/X0,int_2/'
reject fold p82 's/, vppi5//'
reject guard ssp133 's/~spl56 | //'
reject definition ssp133 's/sdef32/sdef33/'
reject component ssp133 's/spl32/spl33/'
reject final sat_ref 's/, sct539//'
reject branch sat_ref 's/, ssp1510//'
reject duplicate sat_ref 's/sct541/sct541, sct541/'
reject uncited sat_ref 's/sct541/p7143/'
cp "$stage/enabled.p" "$stage/original.p"
cp "$stage/input" "$stage/unchanged.input"
sed 's/mod(N,2) != 0/mod(N,2) != 1/' "$stage/unchanged.input" > "$stage/input"
check original Unknown
grep -Fq 'erased TFF source refused: f25' "$stage/original.log"
mv "$stage/input" "$stage/original.input"
mv "$stage/unchanged.input" "$stage/input"
echo 'SWW633_2 fast exponentiation replay passed, 342 records and 32 negative controls'
