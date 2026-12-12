#!/usr/bin/env bash
# Explicit naming settings use the same input pass for model search and clausal lanes.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
data=$(cd "$(dirname "$0")" && pwd)/data/fmb
decoder=$(cd "$(dirname "$0")/../.." && pwd)/tools/casc/vstrat.py
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400
run() {
  THVM_TPTP_LANE="$2" "$solver" --wall=3 --proof "${3:-$data/naming.p}" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}
model() {
  grep -q '^% SZS status Satisfiable ' "$tmp/$1.out"
  grep -q '^% SZS output start FiniteModel ' "$tmp/$1.out"
  # Exactly two elements. Read a and b from the table and evaluate all three axioms.
  local a b
  a=$(awk -F"'" '/^tff\(a_definition,axiom,a = / { print $2 }' "$tmp/$1.out")
  b=$(awk -F"'" '/^tff\(b_definition,axiom,b = / { print $2 }' "$tmp/$1.out")
  test -n "$a"
  test -n "$b"
  test "$a" != "$b"
  test "$(grep -c "^tff('declare_\\\$i" "$tmp/$1.out")" = 2
  tr -d ' &' < "$tmp/$1.out" > "$tmp/table"
  for elem in "$a" "$b"; do
    grep -Fq ",type,'$elem':\$i)." "$tmp/table"
  done
  for pred in p q r; do
    grep -Fxq "~$pred('$a')" "$tmp/table"
    grep -Fxq "$pred('$b')" "$tmp/table"
  done
}
run base fmb
model base
saved=$(uv run --offline --no-project python -B "$decoder" spec fmb+10_1_sil=64000:random_seed=3878815347:i=22061:nm=2:gsp=on_137)
test "$saved" = fmb:cnf=2,nm=2
run naming "$saved"
run short fmb:nm=2
run new fmb:nm=2,cnf=3
run off fmb:cnf=2,nm=0
run max fmb:nm=32767
run pg fmb:cnf=1
for key in naming short new off max pg; do model "$key"; done
cmp "$tmp/naming.out" "$tmp/short.out"
grep -q '^tptp load cnf=2 nm=2 ' "$tmp/naming.trace"
grep -q '^tptp load cnf=2 nm=2 ' "$tmp/short.trace"
grep -q '^tptp load cnf=3 nm=2 ' "$tmp/new.trace"
grep -q '^tptp load cnf=2 nm=0 ' "$tmp/off.trace"
grep -q '^tptp load cnf=2 nm=32767 ' "$tmp/max.trace"
grep -q '^tptp load cnf=1 nm=8 ' "$tmp/pg.trace"
if grep -q '^tptp load cnf=' "$tmp/base.trace"; then exit 1; fi
clauses() { awk '/^tptp load / { print $(NF-1) }' "$tmp/$1.trace"; }
test "$(clauses naming)" = 11
test "$(clauses new)" = 10
test "$(clauses off)" = 13
for key in naming short new off max pg; do
  n=$(clauses "$key")
  grep -q "^fmb frontend $n clauses$" "$tmp/$key.trace"
  grep -q "($n flat)$" "$tmp/$key.trace"
done
if grep -q '^fmb frontend ' "$tmp/base.trace"; then exit 1; fi
run combined fmb:as=function,nm=2,ss=3,cnf=3 "$data/adjust_function.p"
grep -q '^tptp load cnf=3 nm=2 ' "$tmp/combined.trace"
grep -q '^fmb verified function size 3 records 8$' "$tmp/combined.trace"
for bad in nm= nm=1 nm=-1 nm=32768 nm=2x nm=0,nm=2 nm=2,nm=2 cnf=0 cnf=4 cnf=3,cnf=2 cnf=3,; do
  run invalid "fmb:$bad"
  grep -q '^% SZS status Error ' "$tmp/invalid.out"
  if grep -Eq '^(fmb |tptp load )' "$tmp/invalid.trace"; then exit 1; fi
done
echo "FMB clauses default $(clauses base), naming $(clauses naming), NewCNF $(clauses new), off $(clauses off)"
