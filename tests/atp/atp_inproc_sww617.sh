#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/native_replay/sww617/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=2,unfold_defs=0,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.fde=2,smt=1,tha=1,awr=1:1024,vq=1,cnf=2,nm=0

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 14 "$solver" --proof --wall=9 "$stage/input" >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" >"$stage/$name.search"
}

run disabled ,norm_ineq=0
grep -q '^% SZS status Timeout ' "$stage/disabled.out"
run enabled ,norm_ineq=1
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" >"$stage/fresh.p"
grep -q 'inference(inequality_normalization' "$stage/fresh.p"
# The altered proofs are copies of a saved one.
cp "$root/tests/atp/data/tfa/native_replay/sww617/proof" "$stage/enabled.p"
test "$(grep -c 'inference(inequality_normalization' "$stage/enabled.p")" = 9
test "$(grep -c 'inference(arithmetic_tautology' "$stage/enabled.p")" = 4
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
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/enabled.log")" = 125
grep -Fq 'problem_formulas=96 problem_declarations=77 problem_unread=0' "$stage/enabled.log"
grep -Fq 'erased TFF AVATAR final conflict checked: 15 clauses over 12 names' "$stage/enabled.log"
test "$(grep -c 'rule=inequality_normalization verdict=VALID' "$stage/enabled.log")" = 9
sed '/^cnf(p109,/s/X2/X5/g' "$stage/enabled.p" > "$stage/renamed.p"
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
reject positive p109 's/int_neg(X1)/int_neg(X0)/' p109
reject unrelated p109 's/sum(X2,X1,X0)/sum(X2,X0,X1)/' p109
reject sign p109 's/int_less/~int_less/' p109
reject zero p109 's/int_less(int_0/int_less(int_1/' p109
reject increment p85 's/int_1/int_2/' p85
reject variable p85 's/sk1(X0,X1)/sk1(X1,X0)/' p85
reject missing p189 's/ | ~solution(X2,X0)//' p189
reject citation p181 's/c124, theory/c128, theory/' p181
reject theory p181 's/theory(arithmetic)/theory(equality)/'
reject unattributed p109 's/, theory(arithmetic)//'
reject status p109 's/status(thm)/status(esa)/'
reject operand p87 's/int_neg(sk2(X0,X1))/int_neg(sk3(X0,X1))/' p87
reject bound p89 's/int_sum(n,int_neg/int_sum(int_1,int_neg/' p89
reject split_var p93 's/sk1(X0,X1)/sk1(X2,X1)/' p93
reject merged_var p95 's/X1/X0/g' p95
reject repeated p97 's/sk3(X0,X1)/sk1(X0,X1)/' p97
reject witness f95_sk 's/sk12/sk11/'
reject tag f103 's/const(X1,X2,X3)/const(X1,X2,X2)/'
reject bridge p426 's/c160, p352/c160, p350/' p426
reject guard p314 's/ | ~spl5//' p314
reject cardinal p287 's/int_neg(n)/int_neg(int_1)/' p287
reject gap p6793 's/int_1/int_2/' p6793
reject cyclic p6796 's/sk3(/sk1(/' p6796
for id in 0 2 3 4 5; do
  reject "conflict$id" sat_ref "s/, sct$id//" sat_ref
done
cp "$stage/enabled.p" "$stage/original.p"
sed 's/\$lesseq(J,I)/$lesseq(I,J)/' "$root/tests/atp/data/tfa/native_replay/sww617/input" > "$stage/input"
check original Unknown
grep -Fq 'erased TFF source refused: f47' "$stage/original.log"
cp "$root/tests/atp/data/tfa/native_replay/sww617/input" "$stage/input"
echo 'SWW617_2 inequality normalization replay passed'
