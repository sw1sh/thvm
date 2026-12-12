#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input" <<'PROBLEM'
fof(ax, axiom, ![X]: (X = c => p(X))).
fof(goal, conjecture, p(c)).
PROBLEM
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:select=1,sup=1,avatar=0,der=0,input_eq_resolution=0,fsr=0,bsr=0,awr=1:1
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
run ordinary ''
run enabled ',erd_off=0'
cmp "$tmp/ordinary.search" "$tmp/enabled.search"
cmp "$tmp/ordinary.proof" "$tmp/enabled.proof"
run disabled ',erd_off=1'
grep -Fq '[TP] final: 1. p(c)' "$tmp/ordinary.trace"
grep -Fq 'inference(equality_resolution_with_deletion' "$tmp/ordinary.proof"
grep -Fq '[TP] final: 1. X0 != c | p(X0)' "$tmp/disabled.trace"
grep -Fq 'inference(equality_resolution,' "$tmp/disabled.proof"
if grep -q 'equality_resolution_with_deletion' "$tmp/disabled.proof"; then exit 1; fi
for bad in -1 2 256 '1,vpp.erd=1' '1,vpp.erd=256'; do
  THVM_TPTP_LANE="$cfg,erd_off=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
mkdir "$tmp/altered"
sed 's/X = c/X = d/' "$tmp/input" > "$tmp/altered/input"
for name in ordinary disabled; do
  cp "$tmp/$name.proof" "$tmp/altered/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/altered/$name.proof" > "$tmp/altered/$name.check" 2>&1
  grep -q '^% SZS status VerifiedBad ' "$tmp/altered/$name.check"
done
mkdir "$tmp/occurs"
cat "$tmp/input" > "$tmp/occurs/input"
echo 'fof(cycle, axiom, ![X]: (X != f(X) | p(X))).' >> "$tmp/occurs/input"
(
  tmp="$tmp/occurs"
  run cycle-default ''
  run cycle-off ',erd_off=1'
  for name in cycle-default cycle-off; do
    grep -Fq '[TP] final: 3. X0 != f(X0) | p(X0)' "$tmp/$name.trace"
  done
)
echo 'inproc equality resolution with deletion: ok'
