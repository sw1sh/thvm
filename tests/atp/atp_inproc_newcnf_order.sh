#!/usr/bin/env bash
# NewCNF's clauses in the order Vampire 5.1.2 numbers them (newcnf=on): the
# two halves of an equivalence hold the same atoms, a repeated literal is
# written once and a tautology is left out.  updr_off=1 keeps the pure q.
#
# Usage: tests/atp/atp_inproc_newcnf_order.sh [bin/tptp_inproc]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
check() {
  printf '%s\n' "$2" > "$tmp/input.p"
  THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 \
  THVM_TPTP_LANE=cfg:select=28,sup=1,discount=0,vorder=2,cnf=5,nm=8,awr=1:1,sp=1,vq=1,split_entry=1,updr_off=1 \
    timeout 10 "$solver" --wall=2 "$tmp/input.p" > "$tmp/out" 2> "$tmp/trace" || true
  sed -n 's/^\[TP\] final: [0-9]*\. \(.*\) {.*/\1/p' "$tmp/trace" > "$tmp/have"
  printf '%s\n' "$3" > "$tmp/want"
  if grep -q 'not matched' "$tmp/trace" || ! diff "$tmp/want" "$tmp/have" >&2; then
    echo "NewCNF's clauses in another order: $1" >&2
    exit 1
  fi
}
check halves 'fof(a, axiom, ! [Y] : (p(Y) <=> p(c))).' '~p(c) | p(X0)
p(c) | ~p(X0)'
check repeated 'fof(a, axiom, ! [X] : ((q(X) | r(X)) <=> (q(X) | s(X)))).' '~s(X0) | r(X0) | q(X0)
s(X0) | q(X0) | ~r(X0)'
echo 'inproc NewCNF clause order: ok'
