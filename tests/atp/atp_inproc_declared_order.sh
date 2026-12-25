#!/usr/bin/env bash
# A typed problem numbers its symbols as it declares them, not as its
# formulas use them: of two constants the one declared last is the greater.
#
# Usage: tests/atp/atp_inproc_declared_order.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1
for last in a b; do
  first=$([[ $last == a ]] && echo b || echo a)
  cat > "$tmp/input.p" <<INPUT
tff(t, type, t: \$tType).
tff(${first}_type, type, $first: t).
tff(${last}_type, type, $last: t).
tff(p_type, type, p: t > \$o).
tff(same, axiom, a = b).
tff(pa, axiom, p($last)).
tff(use, axiom, ! [X: t] : (p(X) => X = $last)).
INPUT
  THVM_TPTP_LANE=cfg:select=0,sup=1,discount=1,vorder=2,awr=1:1,sp=0 \
    timeout 10 "$solver" --wall=2 "$tmp/input.p" > "$tmp/out" 2> "$tmp/trace" || true
  if ! grep -Eq "^\[TG\] active: [0-9]+\. ~p\(X0\) \| ($first = X0|X0 = $first) " "$tmp/trace"; then
    echo "$last is not rewritten to $first, which is declared before it" >&2
    exit 1
  fi
done
echo 'inproc declared symbol order: ok'
