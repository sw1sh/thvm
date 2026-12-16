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
cnf(seed,negated_conjecture,(~p(a) | g(f(a))!=g(a))).
cnf(fact,negated_conjecture,p(a)).
cnf(rule,axiom,f(a)=a).
EOF
cfg=cfg:avatar=0,discount=0,select=17,fsr=0,bs_off=1,bd_mode=2,fd_mode=0,sup=1,unfold_defs=0,der=0,updr_off=1,goal_tier=1,awr=1:0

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
run disabled ',otter_fd=0'
run discount ',discount=1'
run discount_on ',discount=1,otter_fd=1'
for ext in search proof; do
  cmp "$stage/ordinary.$ext" "$stage/disabled.$ext"
  cmp "$stage/discount.$ext" "$stage/discount_on.$ext"
done
grep -Fq 'active: 3. f(a) = a' "$stage/ordinary.search"
grep -Fq 'inference(superposition,' "$stage/ordinary.proof"
run enabled ',otter_fd=1'
test "$(grep -c '^\[TG\] active:' "$stage/enabled.search")" = 2
grep -Fq 'g(f(a)) != g(a) [resolve 1,0]' "$stage/enabled.search"
grep -Fq 'g(a) != g(a), inference(demodulation, [status(thm)], [p3_f0, c2])' "$stage/enabled.proof"
grep -Fq 'inference(equality_resolution,' "$stage/enabled.proof"

sed '/inference(demodulation,/s/\[p3_f0, c2\]/[p3_f0]/' "$stage/enabled.proof" > "$stage/missing.proof"
check missing VerifiedBad
cp "$stage/enabled.proof" "$stage/changed.proof"
sed 's/f(a)=a/f(a)=b/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check changed VerifiedBad
echo 'Otter passive demodulation, strict replay, negative controls and Discount isolation passed'

# Resolving seed and fact rewrites the target from below. The new
# g(a) redex needs a second equation still waiting in the queue.
cat > "$stage/input" <<'INPUT'
cnf(seed,negated_conjecture,(~p(a) | f(a)=a)).
cnf(fact,negated_conjecture,p(a)).
cnf(target,axiom,h(g(f(a)))!=h(a)).
cnf(passive,axiom,g(a)=a).
INPUT
cfg=${cfg/bd_mode=2/bd_mode=0}
run prior ,otter_fd=1
grep -Fq 'h(g(a)) != h(a) [demod 4,2]' "$stage/prior.search"
run chain ,otter_fd=2
grep -Fq 'h(g(a)) != h(a), inference(demodulation, [status(thm)], [p4, c2])' "$stage/chain.proof"
grep -Fq 'h(a) != h(a), inference(demodulation, [status(thm)], [p5_f0, c3])' "$stage/chain.proof"
grep -Fq 'inference(equality_resolution,' "$stage/chain.proof"
sed 's/\[p5_f0, c3\]/[p5_f0]/' "$stage/chain.proof" > "$stage/lost.proof"
check lost VerifiedBad
run discount_chain ,discount=1,otter_fd=2
run discount_base ,discount=1
cmp "$stage/discount_chain.search" "$stage/discount_base.search"
cmp "$stage/discount_chain.proof" "$stage/discount_base.proof"
for bad in otter_fd=-1 otter_fd=3 otter_fsr=2; do
  THVM_TPTP_LANE="$cfg,$bad" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/error.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error.out"
done

# A retained replacement equation itself simplifies an older target.
cat > "$stage/input" <<'INPUT'
cnf(seed,negated_conjecture,(~p(a) | f(b)=b)).
cnf(fact,negated_conjecture,p(a)).
cnf(target,axiom,h(g(g(a)))!=h(b)).
cnf(bridge,axiom,g(g(a))=f(b)).
INPUT
run single ,otter_fd=1
run cascade ,otter_fd=2
grep -Fq 'h(b) != h(b), inference(superposition,' "$stage/single.proof"
grep -Fq 'g(g(a)) = b, inference(demodulation, [status(thm)], [p4, c3])' "$stage/cascade.proof"
grep -Fq 'h(b) != h(b), inference(demodulation, [status(thm)], [p5, c2])' "$stage/cascade.proof"
sed 's/\[p5, c2\]/[p4, c2]/' "$stage/cascade.proof" > "$stage/skipped.proof"
check skipped VerifiedBad

# Under Vampire's order the inputs rewrite each other on their way into the
# queue: the hypothesis is never selected as read, whichever of the two
# enters first.
cfg=${cfg/bd_mode=0/bd_mode=1}
for order in forward backward; do
  if [ "$order" = forward ]; then
    printf '%s\n' 'cnf(hyp,axiom,g(f(a))=c).' 'cnf(def,axiom,f(a)=b).' > "$stage/input"
  else
    printf '%s\n' 'cnf(def,axiom,f(a)=b).' 'cnf(hyp,axiom,g(f(a))=c).' > "$stage/input"
  fi
  echo 'cnf(goal,negated_conjecture,g(b)!=c).' >> "$stage/input"
  run "entry_$order" ,otter_fd=2,vorder=1
  if grep -F 'active:' "$stage/entry_$order.search" | grep -Fq 'g(f(a))'; then
    exit 1
  fi
  grep -Eq 'c = g\(b\), inference\(demodulation, \[status\(thm\)\], \[c[01], c[01]\]\)' "$stage/entry_$order.proof"
  run "late_$order" ,otter_fd=1,vorder=1
  grep -F 'active:' "$stage/late_$order.search" | grep -Fq 'g(f(a))'
done
echo 'Otter input demodulation in both entry orders passed'
