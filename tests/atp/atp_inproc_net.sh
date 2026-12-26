#!/usr/bin/env bash
# The lane under the learned clause priority opens a first-order problem outside EPR,
# after one probe for a small model and a short saturation, and runs on no other problem.
# Its proof passes the strict checker, and an open problem is not refuted.  The model
# search keeps 0.12 of the wall for its last slot: on SWW875+1 of TPTP (16 formulas,
# countersatisfiable) that decides it at --wall=15.  The saturation decides at once a
# problem that has no finite model and no model of linear-model's.  Five more lanes
# under the priority follow the lane's long slot.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
unset THVM_TPTP_LANE
export TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
# It has no finite model, or a fast machine settles it in the probe for a small one.
cat > "$stage/open" <<'PROBLEM'
fof(left_unit,axiom,![X]: m(e,X) = X).
fof(left_inverse,axiom,![X]: m(i(X),X) = e).
fof(assoc,axiom,![X,Y,Z]: m(m(X,Y),Z) = m(X,m(Y,Z))).
fof(sub_e,axiom,s(e)).
fof(sub_m,axiom,![X,Y]: ((s(X) & s(Y)) => s(m(X,i(Y))))).
fof(either,axiom,![X]: (s(X) | t(X) | t(i(X)))).
fof(in,axiom,~t(a)).
fof(in_i,axiom,(t(i(a)) => s(a))).
fof(injective,axiom,![X,Y]: (f(X) = f(Y) => X = Y)).
fof(not_onto,axiom,![X]: f(X) != e).
fof(pairs,axiom,![X,Y,U,V]: (k(X,Y) = k(U,V) => (X = U & Y = V))).
fof(goal,conjecture,s(m(a,b))).
PROBLEM
cat > "$stage/cnf" <<'PROBLEM'
cnf(a1,axiom,(p(X) | q(f(X)))).
cnf(a2,axiom,(~p(X) | q(f(X)))).
cnf(a3,axiom,(~q(X) | r(X,f(X)))).
cnf(goal,negated_conjecture,~r(f(a),f(f(a)))).
PROBLEM
# The first four lanes after the structural passes, which take no slot.
first() {
  sed -n 's/^tptp lane \([^ :]*\) *[0-9.]*\.\. .*/\1/p' "$1" |
    awk '!/^(horn-detachment|ground-join|isolated)$/ && !s[$1]++ && n++ < 4' | tr '\n' ' '
}
opening='fmb-small linear-model vs-ott+10_1c vamp-x-tgt-net '

cp "$root/tests/atp/data/fof/SEU058+1.p" "$stage/input"
timeout -k 2 20 "$solver" --proof --wall=15 "$stage/input" > "$stage/proof" 2> "$stage/log"
[ "$(first "$stage/log")" = "$opening" ]
grep '^tptp lane vamp-x-tgt-net ' "$stage/log" | grep -q ' r=1$'
grep -q '^% SZS status Theorem ' "$stage/proof"
timeout 14 "$checker" --check --szs "$stage/proof" > "$stage/verdict"
grep -q '^% SZS status VerifiedGood ' "$stage/verdict"

timeout -k 2 20 "$solver" --wall=5 "$stage/cnf" > "$stage/out" 2> "$stage/log"
grep -q '^% SZS status Unsatisfiable ' "$stage/out"
if grep -q '^tptp lane vamp-x-tgt-net ' "$stage/log"; then exit 1; fi

timeout -k 2 20 "$solver" --wall=5 "$stage/open" > "$stage/out" 2> "$stage/log"
[ "$(first "$stage/log")" = "$opening" ]
if grep -Eq '^% SZS status (Unsatisfiable|Theorem) ' "$stage/out"; then exit 1; fi

timeout -k 2 20 "$solver" --wall=5 "$root/tests/atp/data/fof/SWW875+1.p" > "$stage/out" 2> "$stage/log"
after=$(awk '/^tptp lane [^ ]+ +[0-9.]+\.\./ {if (n == 2 && k++ < 5) print $3; if ($3 == "vamp-x-tgt-net") n++}' "$stage/log" | tr '\n' ' ')
# Vampire's schedule follows the last fitted lane.
[ "$after" = 'vs-ott+1002_10 v-lrs v-lrs v-ott v-dis ' ]
grep -E '^tptp lane fmb-resume +[0-9]' "$stage/log" |
  awk '{if ($5 - $4 >= 0.4 || $NF == "r=1") ok = 1} END {exit !ok}'
# No linear function numbers pairs one to one.
cat > "$stage/infinite" <<'PROBLEM'
fof(step,axiom,![X,Y]: (p(X) => p(k(X,Y)))).
fof(pairs,axiom,![X,Y,U,V]: (k(X,Y) = k(U,V) => (X = U & Y = V))).
fof(start,axiom,![X,Y]: k(X,Y) != d).
fof(d,axiom,p(d)).
fof(goal,conjecture,p(e)).
PROBLEM
# With a proof asked for, the model search still gets its chance and the status stays.
for flag in --wall=5 --proof; do
  timeout -k 2 20 "$solver" --wall=5 "$flag" "$stage/infinite" > "$stage/out" 2> "$stage/log"
  grep -q '^% SZS status CounterSatisfiable ' "$stage/out"
  grep '^tptp lane vs-ott+10_1c ' "$stage/log" | grep -q ' r=2$'
done
grep -Eq '^tptp lane fmb(-resume)? .* r=0$' "$stage/log"
echo 'The lane under the learned clause priority: place, replay, open goal and last model slot passed'
