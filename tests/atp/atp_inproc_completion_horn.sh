#!/usr/bin/env bash
# The completion lanes of the clausal schedule take Horn clauses only. For
# others their equations encode the disjunctions, which gave none of 2,357
# clausal proofs and cost up to 1.5 s of 15. Every model of the combinators S
# and K is infinite, so both inputs reach the schedule.
# Usage: atp_inproc_completion_horn.sh [bin/tptp_inproc or bin/FindProof]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
one=
case $("$solver" --help 2>&1 | head -n 40) in *--szs*) one="--szs --cores=1" ;; esac

cat > "$tmp/horn" <<'P'
cnf(k,axiom,a(a(k,X),Y) = X).
cnf(s,axiom,a(a(a(s,X),Y),Z) = a(a(X,Z),a(Y,Z))).
cnf(distinct,axiom,s != k).
cnf(pq,axiom,(~ p(a(X,k)) | ~ q(X))).
cnf(p,axiom,p(X)).
P
sed 's/p(X))\.$/(p(X) | q(X)))./' "$tmp/horn" > "$tmp/other"
grep -q '^cnf(p,axiom,(p(X) | q(X)))\.$' "$tmp/other"

lanes() {
  THVM_ATP_SCHED_MAX_PAR=1 THVM_TPTP_TRACE=1 timeout 20 "$solver" $one --wall=4 "$tmp/$1" > "$tmp/out" 2> "$tmp/trace" || true
  grep -q '^tptp slot ueq-wm$' "$tmp/trace" || { echo "$1: the schedule was not reached" >&2; exit 1; }
  grep -c '^tptp lane ueq-' "$tmp/trace" || true
}
[ "$(lanes horn)" -ge 2 ] || { echo "no completion on Horn clauses" >&2; exit 1; }
[ "$(lanes other)" = 0 ] || { echo "completion ran on clauses that are not Horn" >&2; exit 1; }
echo 'Completion in the clausal schedule on Horn clauses only: ok'
