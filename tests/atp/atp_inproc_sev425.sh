#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=0,sp=9,spb=0,s2a=0,slsq=0,sup=1,discount=1,goal_tier=-1,sine=-1,lpo=1,fsr=0,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=10,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=2,tha=1,ev=1,awr=1:1,vq=1,vavatar=1,acc=0,tfa_simple=1,sel_untag=1,tfa_fsine=1/2/0/0,tfa_iff=2
run_case() {
  local fixture=$root/tests/atp/data/tfa/native_replay/$1
  cp "$fixture/input" "$stage/input"
  THVM_TPTP_LANE="$cfg$2" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -Fq '~member(X0,empty_set) [input]' "$stage/$1.trace"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  erased "$1.proof" "native_replay/$1/proof"
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fq 'erased TFF split equivalences=2' "$stage/$1.check"
  grep -Fq "erased TFF verified: $3 records" "$stage/$1.check"
  grep -Fxq "% SZS status VerifiedGood for $1.proof" "$stage/$1.check"
}
run_case sev425 '' 251
for term in sF7 sF9 sF13; do
  grep -Fq "cardinality($term) = int_1 [paramod 690," "$stage/sev425.trace"
done
run_case sev424 ',alpa=1' 238

check_extra() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
reject_cc() {
  sed "/^cnf(p3388,/s/$2/$3/" "$stage/cc.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/cc.proof" "$stage/$1.proof" || exit 1
  check_extra "$1" Unknown
}
THVM_TPTP_LANE="${cfg/acc=0/acc=1}" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/cc.out" 2> "$stage/cc.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/cc.out" > "$stage/cc.proof"
erased cc.proof erased/sev424-cc.proof
check_extra cc VerifiedGood
grep -Fq 'step=p3388 rule=theory_tautology_sat_conflict verdict=VALID' "$stage/cc.check"
grep -Fq 'erased TFF verified: 345 records' "$stage/cc.check"
reject_cc changed_sum 'int_sum(int_1,sF14)' 'int_sum(int_1,sF13)'
reject_cc changed_operand 'cardinality(sF5) !=' 'cardinality(sF7) !='
reject_cc changed_sign 'cardinality(sF9) =' 'cardinality(sF9) !='
reject_cc equality_source 'theory(equality)' 'theory(arithmetic)'
reject_cc variable 'cardinality(sF5) !=' 'cardinality(X0) !='

THVM_TPTP_LANE="$cfg,anc=3" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/wide.out" 2> "$stage/wide.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/wide.out" > "$stage/wide.proof"
erased wide.proof erased/sev424-wide.proof
check_extra wide VerifiedGood
grep -Fq 'erased TFF verified: 455 records' "$stage/wide.check"
grep -Fq 'AVATAR final conflict checked: 91 clauses over 90 names' "$stage/wide.check"
reject_wide() {
  sed "/^cnf(sat_ref,/s/$2/$3/" "$stage/wide.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/wide.proof" "$stage/$1.proof" || exit 1
  check_extra "$1" Unknown
}
reject_wide dropped_high 'ssp6643, ' ''
reject_wide missing_conflict ', sct35' ''
reject_wide replaced_high 'ssp6639' 'ssp0'
reject_wide bad_parent 'ssp6643' 'p15296'
extra=$(printf 'ssp0, %.0s' {1..38})
reject_wide over_limit 'ssp0, ' "${extra}ssp0, "
