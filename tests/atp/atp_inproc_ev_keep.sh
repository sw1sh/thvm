#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/negated-difference.p
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:avatar=0,tha=1,sup=1,discount=1,unfold_defs=0,der=1,updr_off=1,fsr=0,bs_off=1,cnf=2,nm=0,tfa_simple=1,otter_fd=1

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q "^% SZS status $3 " "$stage/$1.out"
  if [ "$3" != Error ]; then
    grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
    sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  fi
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
reject() {
  sed "$3" "$stage/$1.proof" > "$stage/$2.proof"
  ! cmp -s "$stage/$1.proof" "$stage/$2.proof" || exit 1
  check "$2" Unknown
}

run ordinary '' Timeout
run disabled ',ev_keep=0' Timeout
cmp "$stage/ordinary.search" "$stage/disabled.search"
run invalid ',ev_keep=2' Error
run conflict ',ev=1,ev_keep=1' Error
run enabled ',ev_keep=1' Theorem
law='int_neg(int_sum(X0,int_neg(X1))) = int_sum(int_neg(X0),X1)'
grep -Fq "[TN] new: $law [paramod 1,0]" "$stage/ordinary.search"
if grep '^\[TG\] active:' "$stage/ordinary.search" | grep -F "$law"; then
  exit 1
fi
grep '^\[TG\] active:' "$stage/enabled.search" | grep -Fq "$law [paramod 1,0]"
check enabled VerifiedGood
grep -Fq 'step=p6 rule=superposition verdict=VALID' "$stage/enabled.check"
grep -Fq 'step=p11 rule=demodulation verdict=VALID' "$stage/enabled.check"
reject enabled parent '/^tff(p6,/s/c1, c0/c0, c0/'
reject enabled image '/^tff(p6,/s/uminus(X0),X1/uminus(X1),X1/'
reject enabled variable '/^tff(p6,/s/uminus(X1)/uminus(X2)/'
reject enabled binder '/^tff(p6,/s/X1:\$int/X1:$real/'
reject enabled wrong_direction '/^tff(p6,/s/uminus(X0),X1/uminus(X0),$uminus(X1)/'
reject enabled rule '/^tff(p6,/s/superposition/unrecognized/'
reject enabled predicate '/^tff(p11,/s/uminus(a),b/uminus(b),a/'
reject enabled no_effect '/^tff(p11,/s/\$sum(\$uminus(a),b)/$uminus($sum(a,$uminus(b)))/'
reject enabled missing '/^tff(p11,/s/p6, //'
sed '/^tff(inverse,/s/=X/=a/' "$fixture" > "$stage/input"
! cmp -s "$fixture" "$stage/input" || exit 1
check enabled Unknown
