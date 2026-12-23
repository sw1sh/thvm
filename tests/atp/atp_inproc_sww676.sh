#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
cp "$root/tests/atp/data/tfa/native_replay/sww676/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=0,sp=1,spb=2,s2a=0,slsq=0,sup=1,discount=1,cnf=2,nm=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,smt=1,tha=1,awr=1:1

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 14 "$solver" --proof --wall=9 "$stage/input" >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" >"$stage/$name.search"
}

run declared ,smt_fun=3
grep -q '^% SZS status Timeout ' "$stage/declared.out"
run enabled ,smt_fun=4
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" >"$stage/enabled.p"
erased enabled.p erased/sww676.proof
test "$(grep -c 'inference(arithmetic_tautology' "$stage/enabled.p")" = 12
check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}
check enabled VerifiedGood
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/enabled.log")" = 362
grep -Fq 'problem_formulas=8 problem_declarations=7 problem_unread=0' "$stage/enabled.log"
grep -Fq 'erased TFF AVATAR final conflict checked: 60 clauses over 42 names' "$stage/enabled.log"
grep -Fq 'int_less(sF5,int_sum(sk9,int_1))' "$stage/enabled.search"
sed '/^cnf(p73,/s/X0/X5/g' "$stage/enabled.p" > "$stage/renamed.p"
check renamed VerifiedGood

reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^[a-z]*($step,/!b" -e "$edit" "$stage/enabled.p" > "$stage/$name.p"
  if cmp -s "$stage/enabled.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [ -n "${4:-}" ]; then
    grep -Eq "step=$4 rule=.*verdict=UNKNOWN" "$stage/$name.log"
  fi
}
reject reversed f6_pd 's/int_less(I,J)/int_less(J,I)/'
reject dependency f2_sk 's/sk0(A,B)/sk0(A,A)/g'
reject source f2_sk 's/f2_nnf/f7_nnf/'
reject witness f7_sk 's/sk9/sk8/'
reject deletion c5 's/c5_pre/c6_pre/'
reject factor p113 's/int_product(int_2/int_product(int_3/' p113
reject polarity p113 's/~int_less(sF5,sk3)/int_less(sF5,sk3)/'
reject midpoint p123 's/int_less(sk7,sF7)/int_less(sk7,sF5)/' p123
reject index p491 's/sF5 = sk9/sF5 != sk9/'
reject successor p512 's/int_1/int_2/' p512
reject decrease p625 's/int_sum(sk8,int_1)/int_sum(sk8,int_m1)/' p625
reject upper p496 's/int_m1/int_m2/' p496
reject lower p516 's/int_less(sk3,int_0)/int_less(sk3,int_m1)/' p516
reject noninteger p113 's/sk3/sk5/g' p113
reject length_argument vppi1 's/length(sk5)/length(sk3)/'
reject midpoint_input vppi5 's/div2(sF4)/div2(sk5)/'
reject gap_array p512 's/sk9/sk5/g' p512
reject duplicate f2_sk 's/sk0/sk3/g'
reject reversed_arguments f2_sk 's/sk0(A,B)/sk0(B,A)/g'
reject dropped_variable p73 's/int_less(X0,sk3)/int_less(sk9,sk3)/'
reject split_variable p73 's/int_less(X0,sk3)/int_less(X1,sk3)/'
reject merged_variables p77 's/X1/X0/g'
reject fold_dependency p77 's/, vppi5//'
reject congruence p487 's/sF5 != sk9/sF5 = sk9/'
reject guard p149 's/ | ~spl16//'
reject offset p149 's/int_1/int_2/'
reject earlier_conflict sat_ref 's/, sct30//' sat_ref
reject later_conflict sat_ref 's/, sct34//' sat_ref
reject final sat_ref 's/, sct52//' sat_ref
reject other_rule f6_pd 's/unused_predicate_definition_removal/unsupported_removal/'
reject other_source f6_pd 's/\[f6\]/[f4]/'
reject wrong_role f2_sk 's/, plain,/, axiom,/'
reject wrong_status f2_sk 's/status(esa)/status(thm)/'
cp "$stage/enabled.p" "$stage/original.p"
sed 's/\$less(I,J)/$less(J,I)/' "$root/tests/atp/data/tfa/native_replay/sww676/input" > "$stage/input"
check original Unknown
grep -Fq 'erased TFF source refused: f6' "$stage/original.log"
cp "$root/tests/atp/data/tfa/native_replay/sww676/input" "$stage/input"
echo 'SWW676_1 binary search strict replay passed'
