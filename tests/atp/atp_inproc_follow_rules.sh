#!/usr/bin/env bash
# Vampire's rules under its order (vorder=2): without superposition an
# equation only rewrites, and the search claims no model; under set of
# support a definition that the search introduces acts on the axioms; a
# split clause leaves the rewriting to its components.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1

run() {
  THVM_TPTP_LANE=$1 timeout -k 2 10 "$solver" --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
}

cat > "$tmp/input" <<'P'
cnf(either, axiom, a = b | c = d).
cnf(pa, axiom, p(a)).
cnf(pc, axiom, p(c)).
cnf(pb, negated_conjecture, ~ p(b)).
cnf(pd, negated_conjecture, ~ p(d)).
P
base=cfg:select=1,vorder=2,discount=1,cnf=4,nm=8,awr=1:1
run "$base,sup=1"
grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
run "$base,sup=0"
grep -Eq '^% SZS status (GaveUp|Timeout) ' "$tmp/out"
grep -q 'saturation not claimed: equality without superposition' "$tmp/log"
if grep -Eq '\] new: .*\[(superpose|paramod)' "$tmp/log"; then
  echo 'superposition ran although it was off' >&2
  exit 1
fi

# Both predicate signs: a clause with a pure predicate goes before the search.
cat > "$tmp/input" <<'P'
cnf(ax, axiom, p(g(X), a)).
cnf(goal, negated_conjecture, ~ p(g(c), b) | ~ p(g(c), c)).
P
run "$base,sup=1,sos=2,fdi=1"
grep -Eq '\] new: p\(sF[0-9]*,a\)' "$tmp/log" || {
  echo 'the definition did not act on the axiom' >&2
  exit 1
}

# Without the redundancy check of demodulation (drc=off) an equation may
# rewrite a copy of itself. A clause that gave way to its component must not.
cat > "$tmp/input" <<'P'
cnf(eq, axiom, f(a) = b).
cnf(p, axiom, p(b)).
P
run "cfg:select=1,vorder=2,sup=1,otter_fd=2,split_entry=1,cnf=4,nm=8,awr=1:1,avatar=1,sac=1,vavatar=1,vav_queue=1,anc=3,drc=2"
grep -Eq '\] active: .*=.*\[split' "$tmp/log" || {
  echo 'a split equation rewrote its own component' >&2
  exit 1
}
echo 'Rules of a follow search passed'
