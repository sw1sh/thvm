#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cat > "$stage/input" <<'EOF'
cnf(pred_rule,axiom,f(a)=a).
cnf(eq_rule,axiom,h(a)=a).
cnf(mixed,axiom,(p(f(a)) | g(h(a))!=g(a))).
cnf(neg,negated_conjecture,~p(f(a))).
EOF
cfg=cfg:avatar=0,discount=1,select=17,fsr=0,bs_off=1,bd_mode=2,fd_mode=0,sup=1,unfold_defs=0,der=0,updr_off=1,goal_tier=0,awr=1:0

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}
run ordinary ''
run disabled ',doe=0'
cmp "$stage/ordinary.search" "$stage/disabled.search"
cmp "$stage/ordinary.proof" "$stage/disabled.proof"
grep -Fq 'p(a) | g(h(a)) != g(a), inference(demodulation, [status(thm)], [c0, c2])' "$stage/ordinary.proof"
run enabled ',doe=1'
grep -Fq 'active: 3. p(f(a)) [reflex' "$stage/enabled.search"
grep -Fq 'active: 4. ~p(f(a)) [input' "$stage/enabled.search"
grep -Fq 'inference(demodulation, [status(thm)], [c1, c2])' "$stage/enabled.proof"
grep -Fq 'inference(equality_resolution,' "$stage/enabled.proof"
if grep -Fq "file('input', pred_rule)" "$stage/enabled.proof"; then
  exit 1
fi
sed 's/h(a)=a/h(a)=b/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check enabled VerifiedBad
echo 'Discount equational demodulation, strict replay and changed rule control passed'
