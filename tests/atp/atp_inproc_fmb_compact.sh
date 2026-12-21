#!/usr/bin/env bash
# A high-arity predicate that depends on a single argument.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_TPTP_LANE=fmb THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
cat > "$stage/two.p" <<'PROBLEM'
cnf(sep,axiom,a != b).
cnf(pos,axiom,rel(a,A,B,C,D,E,F,G,H,I,J,K)).
cnf(neg,axiom,~rel(b,A,B,C,D,E,F,G,H,I,J,K)).
PROBLEM
timeout -k 2 22 "$solver" --proof --wall=15 "$stage/two.p" > "$stage/out"
grep -q '^% SZS status Satisfiable ' "$stage/out"
grep -q '^% SZS output end FiniteModel ' "$stage/out"
test "$(wc -c < "$stage/out")" -lt 4096
test "$(grep -c 'rel(' "$stage/out")" -eq 2
a=$(sed -n 's/^tff(a_definition,axiom,a = \(.*\))\.$/\1/p' "$stage/out")
b=$(sed -n 's/^tff(b_definition,axiom,b = \(.*\))\.$/\1/p' "$stage/out")
test -n "$a"
test -n "$b"
test "$a" != "$b"
grep -Fq 'X12: $i] : (' "$stage/out"
grep -Fq " rel($a,X2,X3,X4,X5,X6,X7,X8,X9,X10,X11,X12)" "$stage/out"
grep -Fq "~rel($b,X2,X3,X4,X5,X6,X7,X8,X9,X10,X11,X12)" "$stage/out"
echo 'Verified both rows of the quantified finite model'

here=$(cd "$(dirname "$0")" && pwd)
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$stage/check"
cat > "$stage/operation.p" <<'PROBLEM'
cnf(third,axiom,op(A,B,C,D,E,F,G,H,I,J,K,L)=C).
cnf(sep,negated_conjecture,a != b).
PROBLEM
timeout -k 2 22 "$solver" --proof --wall=15 "$stage/operation.p" > "$stage/model"
test "$(grep -c 'op(' "$stage/model")" -eq 2
"$stage/check" "$stage/operation.p" "$stage/model" | grep '4097 instances, size 2'
reject() {
  if "$stage/check" "$stage/operation.p" "$stage/edit" 2> "$stage/error"; then
    echo "Unexpected acceptance of $1" >&2
    exit 1
  fi
}
sed 's/X2: \$i/X1: $i/' "$stage/model" > "$stage/edit"
reject 'duplicate binder'
sed 's/op(X1,X2,/op(X1,X1,/' "$stage/model" > "$stage/edit"
reject 'repeated variable'
sed '/& op(/d' "$stage/model" > "$stage/edit"
reject 'missing row'
sed '/& op(/s/\(= .*i_\)2/\11/' "$stage/model" > "$stage/edit"
reject 'wrong value'
grep -q 'violated third' "$stage/error"
echo 'Verified all tuples of the quantified operation and rejected four mutations'
