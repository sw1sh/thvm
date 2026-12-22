#!/usr/bin/env bash
# CSR311_1 uses integer time arguments below uninterpreted predicates. A
# fresh proof must replay; the altered ones are copies of a saved proof.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/event_calculus
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp -R "$fixture/." "$stage/"
export TPTP="$stage" THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_FOF_SAT=1600
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=0,sp=1,spb=0,s2a=0,s2agt=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=0,bsr=0,urr=2,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=1,bs_off=0,awr=3:1
THVM_TPTP_LANE="$cfg" timeout 17 "$solver" --proof --wall=12 "$stage/input" > "$stage/solver.log"
grep -q '^% SZS status Theorem ' "$stage/solver.log"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/solver.log" > "$stage/fresh.proof"
cp "$fixture/proof" "$stage/target.proof"
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.log" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.log" || { tail -9 "$stage/$1.log"; exit 1; }
}
reject() {
  sed "$2" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$stage/target.proof"; then exit 1; fi
  check "$1" 'Unknown|VerifiedBad'
}
THVM_PROOFCHECK_STEPS=1 check fresh VerifiedGood
check target VerifiedGood
grep -Fq 'erased TFF verified: 162 records' "$stage/target.log"
grep -Fq 'problem_formulas=32 problem_declarations=20 problem_unread=0' "$stage/target.log"
grep -Fq 'step=p395 rule=evaluation verdict=VALID' "$stage/target.log"
grep -Fq 'step=sat_ref rule=avatar_sat_refutation verdict=VALID' "$stage/target.log"
reject axiom '/^fof(f56,/s/int_3/int_2/'
reject witness '/^fof(f56,/s/int_2/X/'
reject operation '/^fof(f56,/s/int_sum/int_product/'
reject rhs '/^cnf(p395,/s/int_1/int_2/'
reject predicate '/^cnf(p395,/s/releasedAt/holdsAt/'
reject constant '/^cnf(p395,/s/filling/spilling/'
reject sign '/^cnf(p395,/s/~releasedAt/releasedAt/'
reject theory '/^cnf(p395,/s/, theory(arithmetic)//'
reject parent '/^cnf(p395,/s/p394/p393/'
reject guard '/^cnf(p16205,/s/~spl30/~spl31/'
reject branch '/^cnf(sat_ref,/s/ssp21, //'
reject source '/^fof(f4,/s/keep_holding/keep_not_holding/'
edited() {
  sed "$2" "$fixture/$1" > "$stage/$1"
  if cmp -s "$fixture/$1" "$stage/$1"; then exit 1; fi
  check target 'Unknown|VerifiedBad'
  cp "$fixture/$1" "$stage/$1"
}
edited input 's/holdsAt(filling,at_time(3))/holdsAt(filling,at_time(2))/'
edited input "s/CSR001_0.ax')/CSR001_0.ax',[keep_holding])/"
edited input '/CSR001_0.ax/d'
edited Axioms/CSR001_0.ax '/^tff(keep_holding,/,/^$/s/\$sum(Time,1)/$sum(Time,2)/'
edited Axioms/CSR001_0.ax 's/at_time: \$int/at_time: $real/'
for extra in "include('Axioms/CSR001_1.ax')." 'tff(extra,axiom,broken(,)).' 'tff(keep_holding,axiom,$true).'; do
  printf '%s\n' "$extra" >> "$stage/Axioms/CSR001_0.ax"
  check target Unknown
  cp "$fixture/Axioms/CSR001_0.ax" "$stage/Axioms/CSR001_0.ax"
done
printf '\0' >> "$stage/Axioms/CSR001_0.ax"
check target Unknown
echo 'CSR311_1 typed includes, integer folding and split refutation passed'
