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
cfg=cfg:select=1,sup=1,avatar=0,tha=1,awr=1:0,der=0,fsr=0,bd_mode=2,bs_off=1,lrs=0,discount=1,tfa_simple=1,unfold_defs=0
cat > "$stage/input" <<'TFF'
tff(a_t,type,a:$int).
tff(k_t,type,k:$int).
tff(marked_t,type,marked:$int>$o).
tff(p_t,type,p:$int>$o).
tff(link,axiom,$sum(a,1)=k).
tff(seed,axiom,! [X:$int] : (p(X) => marked($sum(X,1)))).
tff(premise,axiom,p(a)).
tff(goal,conjecture,marked(k)).
TFF
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg,ev=$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}
run sorted 2
test "$(grep -c 'inference(polynomial_evaluation,' "$stage/sorted.proof")" = 2
run offset 3
if grep -q 'inference(polynomial_evaluation,' "$stage/offset.proof"; then
  exit 1
fi
grep -Fq 'marked($sum(a,1)), inference(resolution,' "$stage/offset.proof"
grep -Fq 'marked(k), inference(demodulation, [status(thm)], [p5_f0, c0])' "$stage/offset.proof"
grep -Fq 'step=p5 rule=demodulation verdict=VALID' "$stage/offset.check"
THVM_TPTP_LANE="$cfg,ev=5" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
  > "$stage/invalid.out" 2> "$stage/invalid.trace" || true
grep -q '^% SZS status Error ' "$stage/invalid.out"

cfg=${cfg/select=1/select=0}
run ordered 2
run direct 3
grep -Fq 'step=p7 rule=superposition verdict=VALID' "$stage/ordered.check"
grep -Fq 'step=p5 rule=superposition verdict=VALID' "$stage/direct.check"
reject() {
  sed "$2" "$stage/direct.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/direct.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
  grep -Eq 'step=p5 rule=[^ ]+ verdict=UNKNOWN' "$stage/$1.check"
}
reject witness '/^tff(p5,/s/p(a)/p(k)/'
reject polarity '/^tff(p5,/s/~ (p(a))/(p(a))/'
reject target '/^tff(p5,/s/marked(k)/marked(a)/'
reject unchanged '/^tff(p5,/s/marked(k)/marked($sum(a,1))/'
reject predicate '/^tff(p5,/s/marked(k)/p(k)/'
reject dropped '/^tff(p5,/s/~ (p(a)) | //'
reject citation '/^tff(p5,/s/c0, c1/c1, c1/'
reject unsupported '/^tff(p5,/s/superposition/other_rule/'
sed 's/$sum(a,1)/$sum(a,2)/' "$stage/input" > "$stage/other"
cp "$stage/other" "$stage/input"
check direct Unknown
