#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/native_replay/sww642/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=11,avatar=1,sac=0,lrs=0,sp=1,spb=2,s2a=0,slsq=0,sup=1,discount=1,cnf=2,nm=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,smt=1,tha=1,awr=1:1,tfa_fsine=1/2/0/0,vavatar=1,acc=0,ev=1

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$stage/input" >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" >"$stage/$name.search"
}

run ordinary ''
run off ,ev_offset=0
cmp "$stage/ordinary.search" "$stage/off.search"
run enabled ,ev_offset=2
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'int_sum(int_m1,sk3) = sk6' "$stage/enabled.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" >"$stage/fresh.p"
# The altered proofs are copies of a saved one.
cp "$root/tests/atp/data/tfa/native_replay/sww642/proof" "$stage/enabled.p"

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}
THVM_PROOFCHECK_STEPS=1 check fresh VerifiedGood
check enabled VerifiedGood
grep -Fq 'erased TFF verified: 167 records' "$stage/enabled.log"
grep -Fq 'erased TFF Boolean search nodes=3' "$stage/enabled.log"
grep -Fq 'erased TFF AVATAR final conflict checked: 28 clauses over 26 names' "$stage/enabled.log"
grep -Fq 'problem_formulas=19 problem_declarations=20 problem_unread=0' "$stage/enabled.log"
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/enabled.log")" = 167

reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^[a-z]*($step,/!b" -e "$edit" "$stage/enabled.p" >"$stage/$name.p"
  if cmp -s "$stage/enabled.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}
reject unit p102 's/int_1/int_0/'
reject factor p112 's/sk4 = sF0/sk3 = sF0/'
reject zero p159 's/sk3 = int_0/sk3 = int_1/'
reject product p191 's/sF4,sF6/sF4,sF2/'
reject sign p191 's/sF7 = sF0/sF7 != sF0/'
reject order p198 's/int_m1/int_1/'
reject cut p203 's/int_1/int_3/'
reject unfold p18 's/c3, c5/c3, c4/'
reject missing p69 's/, c5//'
reject alias p69 's/, c4//'
reject rule p18 's/function_definition_unfolding/definition_folding/'
reject sum p141 's/int_1/int_0/'
reject shift p142 's/int_m1/int_1/'
reject constant p142 's/sk6/sk4/'
reject assumption p142 's/ | ~spl34//'
reject theory p142 's/, theory(arithmetic)//'
reject attribution p142 's/p141, theory/p18, theory/'
reject recurrence p149 's/int_m1/int_1/'
reject variable p149 's/int_m1,X0/int_m1,X1/'
reject predicate p149 's/~int_less/int_less/'
reject opaque p149 's/fact1(int_sum/int_neg(int_sum/'
reject inference p150 's/fact1(sk6)/fact1(sk3)/'
reject component p151 's/ | ~spl48//'
reject pivot p196 's/p154/p146/'
reject conclusion sat_ref 's/, sct32//'
reject branch sat_ref 's/, sct34//'
reject unrelated sat_ref 's/ssp50/p152/'
cp "$stage/enabled.p" "$stage/original.p"
sed 's/\$difference(N,1)/$difference(N,2)/' "$root/tests/atp/data/tfa/native_replay/sww642/input" > "$stage/input"
check original Unknown
grep -Fq 'erased TFF source refused: f2' "$stage/original.log"
echo 'SWW642_2 predecessor replay passed, 167 records and 28 negative controls'
