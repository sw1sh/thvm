#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
data=$(cd "$(dirname "$0")" && pwd)/data
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400
run() {
  THVM_TPTP_LANE="$2" "$solver" --wall=3 --proof "$3" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}
source_p="$data/fmb/adjust_function.p"
run target fmb:ss=3,as=function "$source_p"
grep -q '^% SZS status Satisfiable ' "$tmp/target.out"
grep -q '^fmb adjust function projections 2 uniform 1$' "$tmp/target.trace"
grep -q '^fmb verified function size 3 records 8$' "$tmp/target.trace"
test "$(grep -c '^fmb skip ' "$tmp/target.trace")" = 2
if grep -q 'FiniteModel' "$tmp/target.out"; then exit 1; fi
run card fmb:as=function "$data/tff/card_counter.p"
grep -q '^% SZS status CounterSatisfiable ' "$tmp/card.out"
grep -q '^fmb adjust function projections 1 uniform 1$' "$tmp/card.trace"
grep -q '^fmb verified function size 2 records ' "$tmp/card.trace"
for mutation in 'pick(red) != pick(blue)' 'mark(pick(red),flip(blue))' 'red = blue'; do
  { cat "$source_p"; printf 'tff(extra,axiom,%s).\n' "$mutation"; } > "$tmp/contradiction"
  run negative fmb:as=function "$tmp/contradiction"
  grep -Eq '^% SZS status (Unsatisfiable|GaveUp|Timeout) ' "$tmp/negative.out"
  if grep -q '^fmb verified ' "$tmp/negative.trace"; then exit 1; fi
done
run default fmb:ss=3 "$data/fmb/size2.p"
run untyped fmb:as=function,ss=3 "$data/fmb/size2.p"
grep -q '^% SZS status Satisfiable ' "$tmp/untyped.out"
grep -q '^fmb adjust function projections 0 uniform 1$' "$tmp/untyped.trace"
cmp "$tmp/default.out" "$tmp/untyped.out"
if grep -q '^fmb adjust ' "$tmp/default.trace"; then exit 1; fi
printf 'tff(a,axiom,![X:$int]:$less(X,1)).\n' > "$tmp/arith.p"
run rejected fmb:as=function "$tmp/arith.p"
grep -q '^% SZS status Error ' "$tmp/rejected.out"
for bad in predicate functionx function,ss=0 function,ss=65 function,ss=2,ss=3 function,as=function function,; do
  run invalid "fmb:as=$bad" "$source_p"
  grep -q '^% SZS status Error ' "$tmp/invalid.out"
  if grep -q '^fmb ' "$tmp/invalid.trace"; then exit 1; fi
done
