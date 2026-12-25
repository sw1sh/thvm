#!/usr/bin/env bash
# A clause of more than 64 literals stays whole for a lane whose max_lits
# allows it, and is cut with fresh names for the others.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
awk 'BEGIN {
  printf "cnf(wide,axiom,( ";
  for (i = 0; i < 70; i++) printf "%sq%d(a)", i ? " | " : "", i;
  print " )).";
  for (i = 0; i < 70; i++) printf "cnf(no%d,axiom,( ~ q%d(a) )).\n", i, i;
}' > "$tmp/input"
cfg=cfg:select=0,sup=1,avatar=0,discount=1,fsr=1,awr=1:1,updr_off=1
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 20 "$solver" --proof --wall=10 "$tmp/input" \
    > "$tmp/$1.out" 2> "$tmp/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/$1.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$1.out" > "$tmp/$1.proof"
  timeout 14 "$checker" --check --szs "$tmp/$1.proof" > "$tmp/$1.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$1.check"
}
run cut ,max_lits=64
if grep -q 'tptp load whole=' "$tmp/cut.trace"; then exit 1; fi
run whole ,max_lits=255
grep -Fq 'tptp load whole=1, 71 clause(s)' "$tmp/whole.trace"
echo 'inproc whole clauses: ok'
