#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:1
run() {
  local name=$1
  THVM_TPTP_LANE="$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
proxy() {
  run "$1" "$2"
  grep -Fq 'inference(equality_proxy_replacement,' "$tmp/$1.proof"
  grep -F 'inference(equality_proxy_axiom,' "$tmp/$1.proof" | grep -Fq "$3, inference("
}
cat > "$tmp/input" <<'P'
fof(ax, axiom, ![X]: (p(X) => (X != b | q(X)))).
fof(pb, axiom, p(b)).
fof(goal, conjecture, q(b)).
P
proxy r "$cfg,ep=1,erd_off=1" 'def0(X0,X0)'
cat > "$tmp/input" <<'P'
fof(ax, axiom, a = b).
fof(goal, conjecture, b = a).
P
proxy rs "$cfg,ep=2" '~def0(X0,X1) | def0(X1,X0)'
cat > "$tmp/input" <<'P'
fof(a1, axiom, ![X]: (p(X) => X = b)).
fof(a2, axiom, p(a)).
fof(a3, axiom, b = c).
fof(goal, conjecture, a = c).
P
run ordinary "$cfg"
run disabled "$cfg,ep=0"
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
if grep -q eqproxy_def "$tmp/ordinary.proof"; then exit 1; fi
proxy rst "$cfg,ep=3" '~def0(X0,X1) | ~def0(X1,X2) | def0(X0,X2)'
decoded=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec dis+1_1_ep=RST:av=off)
[[ $decoded == *,ep=3,* ]]
run decoded "$decoded"
grep -q 'inference(equality_proxy_axiom,' "$tmp/decoded.proof"
for bad in -1 4 256 RST; do
  THVM_TPTP_LANE="$cfg,ep=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
cat > "$tmp/input" <<'P'
fof(a1, axiom, a = b).
fof(a2, axiom, p(a)).
fof(goal, conjecture, p(b)).
P
THVM_TPTP_LANE="$cfg,ep=1" timeout 10 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/model.out" 2>&1
grep -q '^% SZS status Timeout ' "$tmp/model.out"
cat > "$tmp/input" <<'P'
fof(fd, axiom, ![X]: f(X)=h(X,X)).
fof(ax, axiom, f(a) = b).
fof(goal, conjecture, b = h(a,a)).
P
proxy fde "$cfg,ep=2,vpp.fde=1" '~def0(X0,X1) | def0(X1,X0)'
grep -Fq 'inference(function_definition_unfolding,' "$tmp/fde.proof"
mkdir "$tmp/changed"
sed 's/h(X,X)/h(X,b)/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/fde.proof" "$tmp/changed/proof"
timeout 14 "$checker" --check --szs "$tmp/changed/proof" > "$tmp/changed/check" 2>&1
grep -q '^% SZS status VerifiedBad ' "$tmp/changed/check"
echo 'inproc equality proxy: ok'
