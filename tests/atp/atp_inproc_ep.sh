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
for bad in -1 5 256 RST; do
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
fof(a1, axiom, a = b).
fof(a2, axiom, p(f(a))).
fof(goal, conjecture, p(f(b))).
P
proxy rstc "$cfg,ep=4" '~def0(X0,X1) | ~p(X0) | p(X1)'
grep -Fq '~def0(X0,X1) | def0(f(X0),f(X1)), inference(equality_proxy_axiom,' "$tmp/rstc.proof"
decoded=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec dis+1_1_ep=RSTC:av=off)
[[ $decoded == *,ep=4,* ]]
run rstc-decoded "$decoded"
sed 's/def0(f(X0),f(X1))/def0(f(X0),f(X0))/' "$tmp/rstc.proof" > "$tmp/rstc-bad.proof"
timeout 14 "$checker" --check --szs "$tmp/rstc-bad.proof" > "$tmp/rstc-bad.check" 2>&1 || true
if grep -q '^% SZS status VerifiedGood ' "$tmp/rstc-bad.check"; then exit 1; fi
# Under Vampire's winning strategy for COL066-1 (sos=on) the goal has no
# inference without the congruence axioms.
col=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec \
  lrs+10_1_sil=2000:sos=on:urr=on:rnwc=on:nwc=0.5:br=off:i=402:ep=RSTC:gsp=on:ss=included:sgt=16)
[[ $col == *,ep=4,* ]]
cp "$here/data/ueq/COL066-1.p" "$tmp/input"
THVM_TPTP_LANE="$col" timeout 20 "$solver" --proof --wall=10 "$tmp/input" > "$tmp/col.out" 2> /dev/null
grep -q '^% SZS status Unsatisfiable ' "$tmp/col.out"
sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/col.out" > "$tmp/col.proof"
timeout 14 "$checker" --check --szs "$tmp/col.proof" > "$tmp/col.check" 2>&1
grep -q '^% SZS status VerifiedGood ' "$tmp/col.check"
THVM_TPTP_LANE="${col/,ep=4,/,}" timeout 10 "$solver" --wall=3 "$tmp/input" > "$tmp/col0.out" 2> /dev/null
grep -q '^% SZS status Timeout ' "$tmp/col0.out"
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
