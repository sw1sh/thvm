#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$here/data/inproc_lanes/equational_tautology.p" "$tmp/input"
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:1
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  grep -Fq ", bridge)" "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
run ordinary ''
run disabled ',etr=0'
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
run enabled ',etr=1'
mkdir "$tmp/altered"
sed 's/~edge(h(Y))/~edge(h(X))/' "$tmp/input" > "$tmp/altered/input"
cp "$tmp/enabled.proof" "$tmp/altered/proof"
timeout 14 "$checker" --check --szs "$tmp/altered/proof" > "$tmp/altered/check" 2>&1
grep -q '^% SZS status VerifiedBad ' "$tmp/altered/check"
grep -q 'formula differs from every problem formula' "$tmp/altered/check"
test "$(grep -c '^\[TP\] final:' "$tmp/ordinary.trace")" -eq 5
test "$(grep -c '^\[TP\] final:' "$tmp/enabled.trace")" -eq 3
for n in 1 2; do
  grep -Fq "[TP] final: $n." "$tmp/ordinary.trace"
  if grep -Fq "[TP] final: $n." "$tmp/enabled.trace"; then exit 1; fi
done
decoded=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec dis+1_1_etr=on)
[[ $decoded == *,etr=1,* ]]
init=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" cfgc check "$decoded")
[[ $init == *'.etr = 1'* ]]
for bad in -1 2 256 on; do
  THVM_TPTP_LANE="$cfg,etr=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc equational tautology removal: ok'
