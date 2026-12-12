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
cnf(seed,negated_conjecture,(~p(a) | ~q(a))).
cnf(fact,negated_conjecture,p(a)).
cnf(unit,axiom,q(a)).
EOF
cfg=cfg:avatar=0,discount=0,select=17,fsr=1,bs_off=1,bd_mode=2,fd_mode=2,sup=1,unfold_defs=0,der=0,updr_off=1,goal_tier=1,awr=1:0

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
run disabled ',otter_fsr=0'
run discount ',discount=1'
run discount_on ',discount=1,otter_fsr=1'
for ext in search proof; do
  cmp "$stage/ordinary.$ext" "$stage/disabled.$ext"
  cmp "$stage/discount.$ext" "$stage/discount_on.$ext"
done
grep -Fq 'active: 3. q(a) [input]' "$stage/ordinary.search"
run enabled ',otter_fsr=1'
if grep -Fq '[TG] active:' "$stage/enabled.search"; then
  exit 1
fi
test "$(grep -c 'inference(resolution,' "$stage/enabled.proof")" = 2
grep -Fq "file('input', unit)" "$stage/enabled.proof"
run no_fsr ',fsr=0,otter_fsr=1'
grep -Fq 'active: 3. q(a) [input]' "$stage/no_fsr.search"
sed 's/,q(a))/,q(b))/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check enabled VerifiedBad
echo 'Otter passive subsumption resolution, strict replay and Discount isolation passed'
