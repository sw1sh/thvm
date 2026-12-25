#!/usr/bin/env bash
# Set of support by theory axioms (Vampire's sos=theory): they start active,
# and the clauses of the problem combine with them and with each other. The
# problem has no conjecture, so an inference that wants a goal clause finds
# nothing.
#
# Usage: tests/atp/atp_inproc_theory_support.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input.p" <<'INPUT'
tff(p_type, type, p: $int > $o).
tff(q_type, type, q: $int > $o).
tff(c_type, type, c: $int).
tff(d_type, type, d: $int).
tff(low, axiom, ! [X: $int] : ($less(X,c) => p(X))).
tff(step, axiom, ! [X: $int] : (p(X) => q(X))).
tff(below, axiom, $less(d,c)).
tff(not_d, axiom, ~ q(d)).
INPUT
base=select=0,sup=1,discount=1,vorder=2,vq=1,awr=1:1,cnf=4,max_lits=255
for lane in sos=4 sos=5 sstl=2 sstl=1; do
  status=$(THVM_TPTP_LANE="cfg:$base,$lane" timeout 10 "$solver" --wall=4 "$tmp/input.p" 2> "$tmp/err" |
           sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
  if [ "$status" != Unsatisfiable ]; then
    echo "$lane gives ${status:-no status}" >&2
    exit 1
  fi
done
echo 'inproc set of support by theory axioms: ok'
