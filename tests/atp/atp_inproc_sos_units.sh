#!/usr/bin/env bash
# Positive unit support is one hop from the original goal constants.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_TPTP_TRACE=1 THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12
cat > "$tmp/input" <<'P'
fof(start,axiom,p(h(a,b))).
fof(other,axiom,p(h(b,b))).
fof(step,axiom,![X,Y] : (p(h(X,Y)) => q(X))).
fof(end,axiom,![X] : (q(X) => r(X))).
fof(goal,conjecture,r(a)).
P
cfg=cfg:select=0,sup=1,sos=2,avatar=0,fsr=0,urr=3,no_br=1,awr=1:1
run() {
  local name=$1
  THVM_TPTP_LANE="$2" "$solver" --proof --wall=3 "$tmp/input" > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TP|TG|TN)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
run ordinary "$cfg"
run disabled "$cfg,sos_units=0"
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
run enabled "$cfg,sos_units=1"
grep -Fq 'p(h(a,b)) {goal:0}' "$tmp/ordinary.search"
grep -Fq 'p(h(a,b)) {goal:1}' "$tmp/enabled.search"
grep -Fq 'p(h(b,b)) {goal:0}' "$tmp/enabled.search"
grep -Eq '^\[TP\] final: .*~p\(h\(.*\)\) .*\{goal:0\}' "$tmp/enabled.search"
mkdir "$tmp/changed"
sed 's/p(h(a,b))/p(h(b,a))/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/enabled.proof" "$tmp/changed/proof"
"$checker" --check --szs "$tmp/changed/proof" > "$tmp/changed/check" 2>&1
grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/changed/check"
for bad in "$cfg,sos_units=2" "$cfg,sos_units=-1" "cfg:sos_units=1" "$cfg,sos_units=1,vpp.erd=1"; do
  THVM_TPTP_LANE="$bad" "$solver" --wall=2 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'In-process set-of-support unit selection passed.'
