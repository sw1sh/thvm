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
# Vampire numbers the axiom after the input and puts it farthest from the goal.
proxy far "$cfg,ep=1,erd_off=1,vorder=2,s2a_formula=1" 'def0(X0,X0)'
grep -Eq 'active: [0-9]+\. def0\(X0,X0\) \[input\] \{.*[{,]a:255,' "$tmp/far.search"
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
run discount "$cfg,discount=1,ep=3,vorder=1,vgen=1"
grep -q 'inference(equality_proxy_axiom,' "$tmp/discount.proof"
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
run rstc-discount "$cfg,discount=1,ep=4,vorder=1,vgen=1"
sed 's/def0(f(X0),f(X1))/def0(f(X0),f(X0))/' "$tmp/rstc.proof" > "$tmp/rstc-bad.proof"
timeout 14 "$checker" --check --szs "$tmp/rstc-bad.proof" > "$tmp/rstc-bad.check" 2>&1 || true
if grep -q '^% SZS status VerifiedGood ' "$tmp/rstc-bad.check"; then exit 1; fi
# Under Vampire's winning strategy for COL066-1 (sos=on) the goal has no
# inference without the congruence axioms.
cp "$here/data/ueq/COL066-1.p" "$tmp/input"
timeout 20 "$solver" --ueq-lane=ueq-v25-23 --proof --wall=10 "$tmp/input" > "$tmp/col.out" 2> "$tmp/col.trace"
grep -q '^% SZS status Unsatisfiable ' "$tmp/col.out"
sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/col.out" > "$tmp/col.proof"
timeout 14 "$checker" --check --szs "$tmp/col.proof" > "$tmp/col.check" 2>&1
grep -q '^% SZS status VerifiedGood ' "$tmp/col.check"
col=cfg:select=9,avatar=1,sp=1,sup=1,sos=2,urr=3,no_br=1,bd_mode=2,der=1,awr=1:1,fsr=1,vorder=1,nwc=0.5,rnwc=1
THVM_TPTP_LANE="$col" timeout 10 "$solver" --wall=3 "$tmp/input" > "$tmp/col0.out" 2> /dev/null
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
# A typed problem has a proxy for each sort with equations.
cat > "$tmp/input" <<'P'
tff(s, type, s: $tType).
tff(t, type, t: $tType).
tff(a, type, a: s).
tff(b, type, b: s).
tff(c, type, c: t).
tff(d, type, d: t).
tff(p, type, p: (s * t) > $o).
tff(one, axiom, ! [X: s, Y: t] : (p(X,Y) => (X = b | Y = d))).
tff(two, axiom, p(a,c)).
tff(three, axiom, a != b).
tff(goal, conjecture, d = c).
P
proxy typed "$cfg,ep=2" '~ (def1(X0,X1)) | def1(X1,X0)))'
grep -Eq '^tff\(eqproxy_def, definition, .*X0:s,X1:s.*def0\(X0,X1\) <=> ' "$tmp/typed.proof"
grep -Eq '^tff\(eqproxy_def1, definition, .*X0:t,X1:t.*def1\(X0,X1\) <=> ' "$tmp/typed.proof"
if grep -q thvm_eq_ "$tmp/typed.proof"; then exit 1; fi
sed 's/eqproxy_def1\])/eqproxy_def])/' "$tmp/typed.proof" > "$tmp/typed-bad.proof"
timeout 14 "$checker" --check --szs "$tmp/typed-bad.proof" > "$tmp/typed-bad.check" 2>&1 || true
if grep -q '^% SZS status VerifiedGood ' "$tmp/typed-bad.check"; then exit 1; fi
# With arithmetic the proof shows the proxies as the equalities they stand for.
hidden() {
  run "$1" "$2"
  grep 'inference(theory_tautology_sat_conflict,' "$tmp/$1.proof" | grep -q ' != '
  if grep -q 'def0\|eqproxy' "$tmp/$1.proof"; then exit 1; fi
  sed '/inference(theory_tautology_sat_conflict,/s/ != / = /' "$tmp/$1.proof" > "$tmp/$1-bad.proof"
  timeout 14 "$checker" --check --szs "$tmp/$1-bad.proof" > "$tmp/$1-bad.check" 2>&1 || true
  if grep -q '^% SZS status VerifiedGood ' "$tmp/$1-bad.check"; then exit 1; fi
}
for case_name in int:2 real:2.0; do
  sort=${case_name%:*} two=${case_name#*:}
  cat > "$tmp/input" <<P
tff(a, type, a: \$$sort).
tff(c, type, c: \$$sort).
tff(p, type, p: \$$sort > \$o).
tff(a1, axiom, ! [X: \$$sort] : (p(X) => X = $two)).
tff(a2, axiom, p(a)).
tff(a3, axiom, $two = c).
tff(goal, conjecture, a = c).
P
  hidden "rst-$sort" "$cfg,ep=3"
done
echo 'inproc equality proxy: ok'
