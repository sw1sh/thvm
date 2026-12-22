#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:select=0,sup=1,avatar=0,tha=1,awr=1:0,der=0,fsr=0,bd_mode=2,bs_off=1,lrs=0,discount=1,ev=2,tfa_simple=1,unfold_defs=0

cat > "$stage/input" <<'TFF'
tff(f_t,type,f:$int>$int).
tff(a_t,type,a:$int).
tff(link,axiom,f(a)=a).
tff(goal,conjecture,~ $less(f(a),a)).
TFF
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg,fd_mode=$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}
run rewritten 0
grep -Fq 'int_less(a,a) [demod 0,1]' "$stage/rewritten.trace"
grep -Fq 'step=p3 rule=demodulation verdict=VALID' "$stage/rewritten.check"
grep -Fq 'step=p4 rule=evaluation verdict=VALID' "$stage/rewritten.check"
run unchanged 2
grep -Fq 'rule=arithmetic_tautology verdict=VALID' "$stage/unchanged.check"

reject() {
  sed "$2" "$stage/rewritten.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/rewritten.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject citation '/^tff(p4,/s/p3, theory/c1, theory/'
reject theory '/^tff(p4,/s/theory(arithmetic)/theory(equality)/'
reject dropped '/^tff(p4,/s/, theory(arithmetic)//'
reject wrong_term '/^tff(p3,/s/less(a,a)/less(a,f(a))/'
reject sign '/^tff(p3,/s/\$less(a,a)/~ $less(a,a)/'
reject unsupported '/^tff(p4,/s/evaluation/unsupported/'
sed 's/f(a)=a/f(a)!=a/' "$stage/input" > "$stage/other"
cp "$stage/other" "$stage/input"
check rewritten Unknown
