#!/usr/bin/env bash
# fmb:as=group gives each declared sort of typed input a size of its own: a
# sort of two elements beside one of three and one of a single element, where
# no size fits all of them.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1
run() {
  THVM_TPTP_LANE=fmb:as=group timeout 10 "$solver" --wall=4 "$tmp/$1.p" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}
cat > "$tmp/sizes.p" <<'P'
tff(s, type, s: $tType).
tff(t, type, t: $tType).
tff(u, type, u: $tType).
tff(a, type, a: s).
tff(b, type, b: s).
tff(c, type, c: t).
tff(d, type, d: t).
tff(e, type, e: t).
tff(f, type, f: t > s).
tff(g, type, g: (s * s) > t).
tff(h, type, h: (t * u) > u).
tff(two, axiom, a != b & ! [X: s] : (X = a | X = b)).
tff(three, axiom, c != d & c != e & d != e & ! [X: t] : (X = c | X = d | X = e)).
tff(one, axiom, ! [X: u, Y: u] : X = Y).
tff(onto, axiom, ! [X: s] : ? [Y: t] : f(Y) = X).
tff(sym, axiom, ! [X: s, Y: s] : g(X,Y) = g(Y,X)).
P
run sizes
grep -q '^% SZS status Satisfiable ' "$tmp/sizes.out"
grep -Eq '^fmb ms [0-9]+:.*=2 .*=3 .*r=1|^fmb ms [0-9]+:.*=3 .*=2 .*r=1' "$tmp/sizes.trace"

# With a conjecture the same model refutes it.
{ cat "$tmp/sizes.p"; echo 'tff(goal, conjecture, ! [X: t, Y: t] : (f(X) = f(Y) => X = Y)).'; } > "$tmp/refuted.p"
run refuted
grep -q '^% SZS status CounterSatisfiable ' "$tmp/refuted.out"

# Three elements have no injection into two, so nothing is claimed.
{ cat "$tmp/sizes.p"; echo 'tff(into, axiom, ! [X: t, Y: t] : (f(X) = f(Y) => X = Y)).'; } > "$tmp/none.p"
run none || true
if grep -q '^% SZS status \(Satisfiable\|CounterSatisfiable\) ' "$tmp/none.out"; then exit 1; fi

# Forty states told apart by six bits, both sorts open and both sizes behind
# every refutation: the chain of vectors that grow together gets there, where
# the queue alone takes every pair of sizes with a smaller sum first.
awk 'BEGIN {
  for (i = 0; i < 40; i++) {
    for (k = 0; k < 6; k++) {
      printf "fof(b%d_%d, axiom, %sbit(s%d,i%d)).\n", i, k, int(i / 2 ^ k) % 2 ? "" : "~ ", i, k
    }
  }
  print "fof(next, axiom, ! [X] : bit(next(X),i0))."
  print "fof(step, axiom, ! [X,I] : (bit(X,step(I)) | bit(X,I)))."
}' > "$tmp/both.p"
THVM_TPTP_LANE=fmb timeout 10 "$solver" --wall=8 "$tmp/both.p" > "$tmp/both.out" 2> "$tmp/both.trace"
grep -q '^% SZS status Satisfiable ' "$tmp/both.out"
vectors=$(grep -c '^fmb ms ' "$tmp/both.trace")
grep -q '^fmb ms .*r=1' "$tmp/both.trace" && [ "$vectors" -le 150 ] || { echo "both: $vectors vectors"; exit 1; }
echo 'model finder, a size per sort: ok'
