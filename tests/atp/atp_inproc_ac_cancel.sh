#!/usr/bin/env bash
# A single shared product must match on both sides of the negative unit.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/inproc_lanes/NUM741^1.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:select=9,avatar=1,sac=0,lrs=0,sp=1,spb=0,s2a=0,s2a_formula=1,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=3,der=1,cond=1,bce=0,no_br=1,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=1,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=3,doe=0,bs_off=1,gtg=5,awr=1:1,fsine=1/0/8/0
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 13 "$solver" --proof --wall=8 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  grep ' steps ' "$stage/$1.trace"
  grep '^% SZS status' "$stage/$1.out"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  if grep -q '^\[TG\] active:' "$stage/$1.check"; then
    echo "Internal proof search during replay of $1" >&2
    exit 1
  fi
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -9 "$stage/$1.check"; exit 1; }
}
cp "$fixture" "$stage/input"
run default ''
run off ,ac_cancel=0
cmp "$stage/default.search" "$stage/off.search"
grep -q '^% SZS status Timeout ' "$stage/default.out"
run target ,ac_cancel=1
grep -q '^% SZS status Theorem ' "$stage/target.out"
grep -q 'inference(superposition,' "$stage/target.proof"
grep -q 'inference(resolution,' "$stage/target.proof"
grep -Fq "file('input', satz29)" "$stage/target.proof"
grep -Fq "file('input', satz31)" "$stage/target.proof"
check target VerifiedGood
grep -q 'skipped=0 ' "$stage/target.check"
reject() {
  sed "$2" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$stage/target.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject changed_law "s/file('input', satz29)/file('input', satz31)/"
reject missing_law '/^fof(.*file(.*satz31/d'
reject unknown 's/inference(superposition,/inference(ac_assume,/'
reject changed_rule 's/inference(superposition,/inference(resolution,/'
reject altered_product '/^cnf(p13,/s/num(x)/num(y)/'
reject false_link '/^cnf(p12,/s/\[c3, c0\]/[c3, c1]/'
reject bad_close '/^cnf(.*\$false,/s/, p7\]/, c6]/'
reject wrong_goal "s/file('input', satz50)/file('input', k)/"
reject wrong_status 's/negated_conjecture, \[status(cth)/negated_conjecture, [status(thm)/'
for case_name in assoc comm factor; do
  case $case_name in
    assoc) sed '/^thf(satz31,/,/^$/d' "$fixture" > "$stage/input" ;;
    comm) sed '/^thf(satz29,/,/^$/d' "$fixture" > "$stage/input" ;;
    factor) sed '/^thf(satz50,/,/^$/s/den @ z/den @ y/' "$fixture" > "$stage/input" ;;
  esac
  cp "$stage/target.proof" "$stage/$case_name.proof"
  check "$case_name" Unknown
  run "$case_name" ,ac_cancel=1
  if grep -q '^% SZS status Theorem ' "$stage/$case_name.out"; then
    exit 1
  fi
done
