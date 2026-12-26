#!/bin/bash
# A typed problem without functions is grounded with guard predicates before
# any other lane (tools/atp_cli/epr.c). A model of the guarded formulas
# answers for the typed problem: each sort is what its guard holds of.
# STATES pairwise distinct states keep the model search, which climbs from
# one element, out of reach of that size.
#
# Usage: tests/atp/atp_inproc_typed_epr.sh [bin/tptp_inproc or bin/FindProof] [bin/FindProof]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$ROOT/bin/tptp_inproc}
checker=$(realpath "${2:-$ROOT/bin/FindProof}")
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
one=
case $("$solver" --help 2>&1 | head -n 40) in *--szs*) one="--szs --cores=1" ;; esac

# problem GAP: the states c0 .. c(n-1) in a row, the step out of cGAP left out.
problem() {
  awk -v n="${STATES:-60}" -v gap="$1" 'BEGIN {
    print "tff(st,type,st: $tType).\ntff(bit,type,bit: $tType)."
    print "tff(next,type,next: (st * st) > $o).\ntff(reach,type,reach: st > $o).\ntff(v,type,v: (st * bit) > $o)."
    print "tff(b0,type,b0: bit).\ntff(b1,type,b1: bit).\ntff(bits,axiom,b0 != b1)."
    for (i = 0; i < n; i++) {
      printf "tff(c%d,type,c%d: st).\n", i, i
      for (j = 0; j < i; j++) {
        printf "tff(d%d_%d,axiom,c%d != c%d).\n", i, j, i, j
      }
      if (i > 0 && i - 1 != gap) {
        printf "tff(n%d,axiom,next(c%d,c%d)).\n", i, i - 1, i
      }
      closure = closure (i ? " | " : "") "X = c" i
    }
    print "tff(all,axiom,![X:st]: (" closure "))."
    print "tff(start,axiom,(reach(c0) & v(c0,b0)))."
    print "tff(step,axiom,![X:st,Y:st]: ((reach(X) & next(X,Y)) => reach(Y)))."
    print "tff(keep,axiom,![X:st,Y:st,B:bit]: ((next(X,Y) & v(X,B)) => v(Y,B)))."
    printf "tff(goal,conjecture,(reach(c%d) & v(c%d,b0))).\n", n - 1, n - 1
  }'
}

problem 30 > "$stage/open.p"
problem -1 > "$stage/input"
THVM_TPTP_TRACE=1 timeout 20 "$solver" $one --proof --wall=15 "$stage/open.p" > "$stage/out" 2> "$stage/log" || true
grep -q '^% SZS status CounterSatisfiable ' "$stage/out"
if grep -q '^tptp lane ' "$stage/log"; then
  echo "the model came from a later lane"
  exit 1
fi
timeout 20 "$solver" $one --proof --wall=15 "$stage/input" > "$stage/proof.p" 2> /dev/null || true
grep -q '^% SZS status Theorem ' "$stage/proof.p"
(cd "$stage" && THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 timeout 30 "$checker" --check --szs proof.p) |
  grep '^% SZS status VerifiedGood '

# The instances know no arithmetic, so their models do not count for it.
cat > "$stage/int.p" <<'PROBLEM'
tff(q,type,q: $int > $o).
tff(r,type,r: $int > $o).
tff(a,axiom,![X:$int]: (q(X) => $less(X,3))).
tff(b,axiom,![X:$int]: (r(X) => q(X))).
tff(goal,conjecture,![X:$int]: (r(X) => $less(X,4))).
PROBLEM
timeout 20 "$solver" $one --proof --wall=15 "$stage/int.p" > "$stage/out" 2> /dev/null || true
grep -q '^% SZS status Theorem ' "$stage/out"
echo 'atp_inproc_typed_epr: ok'
