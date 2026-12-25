#!/usr/bin/env bash
# Typed search has an equality per uninterpreted sort and no sort tags, so
# X = Y over a one-element sort may only rewrite terms of that sort, and may
# not be dropped the way an equation over the infinite integers can.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
data=$root/tests/atp/data/sorted
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1 THVM_PROOFCHECK_STRICT=1

run() {
  local file=$1 lane=$2 want out dir
  want=$(sed -n 's/^% Status : //p' "$file")
  dir=$stage/$(basename "$file" .p).$lane
  mkdir "$dir"
  cp "$file" "$dir/input"
  if [ "$lane" = default ]; then
    (cd "$dir" && timeout 8 "$solver" --proof --wall=4 input > proof 2> log) || true
  else
    (cd "$dir" && THVM_TPTP_LANE=$lane timeout 5 "$solver" --proof --wall=2 input > proof 2> log) || true
  fi
  out=$(sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$dir/proof" | head -1)
  if [ "$want" = Theorem ]; then
    test "$out" = Theorem || { echo "$file $lane: $out, expected a proof" >&2; return 1; }
    if grep -q 'thvm_eq_' "$dir/proof"; then
      echo "$file $lane: the proof names an internal symbol" >&2
      return 1
    fi
    (cd "$dir" && timeout 15 "$checker" --check --szs proof) > "$dir/check" 2>&1 || true
    grep -q '^% SZS status VerifiedGood ' "$dir/check" || { echo "$file $lane: not replayed" >&2; return 1; }
  else
    case $out in
      Theorem|Unsatisfiable|ContradictoryAxioms) echo "$file $lane: a false statement was proved" >&2; return 1 ;;
      Satisfiable|CounterSatisfiable) test "$out" = "$want" ;;
      Timeout|GaveUp) ;;
      *) echo "$file $lane: no answer" >&2; return 1 ;;
    esac
  fi
}

export -f run
export solver checker stage
for file in "$data"/*.p; do
  for lane in default vamp-pre vamp-lrg vamp-urr vamp-lpo sup-av; do
    echo "$file $lane"
  done
done | xargs -P 6 -L 1 bash -c 'set -euo pipefail; run "$0" "$1"'
# A saturation without arithmetic is a model.
for file in "$data/one_beside_two.p" "$data/one_beside_constants.p"; do
  THVM_TPTP_LANE=cfg:select=10,sup=1,discount=1,awr=1:1 \
    timeout 5 "$solver" --wall=2 "$file" > "$stage/model" 2> "$stage/log" || true
  grep -q "^% SZS status $(sed -n 's/^% Status : //p' "$file") " "$stage/model" ||
    { echo "$file: the saturation is not claimed" >&2; exit 1; }
done
# The equalities of all sorts are one symbol to SInE.  The equation of t is
# the only one of its sort, and is still reached through g, as that of s is.
cat > "$stage/input" <<'P'
tff(s, type, s: $tType).
tff(t, type, t: $tType).
tff(c, type, c: s).
tff(d, type, d: t).
tff(f, type, f: s > t).
tff(g, type, g: t > s).
tff(h, type, h: s > s).
tff(p, type, p: s > $o).
tff(q, type, q: t > $o).
tff(gf, axiom, ! [X: s] : g(f(X)) = X).
tff(fg, axiom, ! [X: t] : f(g(X)) = X).
tff(hh, axiom, ! [X: s] : h(h(X)) = X).
tff(hc, axiom, h(c) = c).
tff(q1, axiom, q(f(c))).
tff(q2, axiom, q(f(h(c)))).
tff(goal, conjecture, p(g(d))).
P
THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_LANE=cfg:select=10,sup=1,discount=1,vorder=2,vq=1,awr=1:1,s2a_formula=1 \
  timeout 5 "$solver" --wall=1 "$stage/input" > "$stage/model" 2> "$stage/log" || true
for eq in 'g(f(X0))' 'f(g(X0))'; do
  grep -Fq "$eq = X0 {goal:0,age:1}" "$stage/log" ||
    { echo "$eq = X0 has no SInE level 1" >&2; exit 1; }
done
echo 'Sorted equality checks passed'
