#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input" <<'PROBLEM'
fof(fd, axiom, ![X]: f(X)=h(X,X)).
fof(pd, axiom, ![X]: (p(X) <=> q(X))).
fof(extra, axiom, spare(a)).
fof(src, axiom, ![X]: q(h(X,X))).
fof(unused, axiom, ![X]: u(X)=g(X,X)).
fof(goal, conjecture, p(f(a))).
PROBLEM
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
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
run ordinary ''
run enabled ',updr_off=0'
cmp "$tmp/ordinary.search" "$tmp/enabled.search"
cmp "$tmp/ordinary.proof" "$tmp/enabled.proof"
for mode in 0 1 2; do
  run "on-$mode" ",vpp.updr=1,vpp.fde=$mode"
  run "off-$mode" ",updr_off=1,vpp.fde=$mode"
  grep -Fq 'spare(a)' "$tmp/off-$mode.trace"
  grep -Fq '~p(X0) | q(X0)' "$tmp/off-$mode.trace"
  grep -Fq 'inference(unused_predicate_definition_removal' "$tmp/on-$mode.proof"
  if grep -Fq 'inference(unused_predicate_definition_removal' "$tmp/off-$mode.proof"; then exit 1; fi
  if grep -Fq 'spare(a)' "$tmp/on-$mode.trace"; then exit 1; fi
done
mkdir "$tmp/altered"
sed 's/f(X)=h(X,X)/f(X)=h(X,k(X))/' "$tmp/input" > "$tmp/altered/input"
for arm in on off; do
  grep -Fq 'u(X0) = g(X0,X0)' "$tmp/$arm-0.trace"
  if grep -Fq 'u(X0) = g(X0,X0)' "$tmp/$arm-2.trace"; then exit 1; fi
  for mode in 0 2; do
    grep -Fq 'f(X0) = h(X0,X0)' "$tmp/$arm-$mode.trace"
    grep -Fq '~p(f(a))' "$tmp/$arm-$mode.trace"
  done
  grep -Fq '~p(h(a,a))' "$tmp/$arm-1.trace"
  grep -Fq 'inference(function_definition_unfolding' "$tmp/$arm-1.proof"
  cp "$tmp/$arm-1.proof" "$tmp/altered/$arm.proof"
  timeout 14 "$checker" --check --szs "$tmp/altered/$arm.proof" > "$tmp/altered/$arm.check" 2>&1
  grep -q '^% SZS status VerifiedBad ' "$tmp/altered/$arm.check"
done
for bad in 'updr_off=-1' 'updr_off=256' 'vpp.updr=2' 'vpp.fde=3' 'updr_off=1,vpp.updr=1' 'vpp.updr=1,updr_off=1'; do
  THVM_TPTP_LANE="$cfg,$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc unused predicate and function definitions: ok'
