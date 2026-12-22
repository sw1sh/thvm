#!/usr/bin/env bash
# The in-process portfolio (bin/tptp_inproc: THVMLink's thvm_wl_tptp_solve,
# the entry TFindProof["TPTP" -> text] calls) is called again and again in one
# kernel, and every allocation of a call is freed when it returns.  One
# process here solves the small problems of tests/atp/data/ twice over: it
# must not crash, and the second pass must answer what the first did.  The
# finite model builder's memo table outliving its call crashed the second
# solve of a satisfiable problem.
#
# Usage: tests/atp/inproc_repeat.sh [bin/tptp_inproc]
#   (make bin/tptp_inproc WL_INCLUDE=<dir holding WolframLibrary.h>)
set -u
INPROC=${1:-bin/tptp_inproc}
DATA=$(cd "$(dirname "$0")" && pwd)/data
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

files=()
for d in fmb epr inproc saturation tfa thf ueq fof avatar tf1; do
  for f in "$DATA/$d"/*.p; do
    [ -e "$f" ] && files+=("$f")
  done
done
n=${#files[@]}

"$INPROC" --wall=5 "${files[@]}" "${files[@]}" > "$TMP/out" 2> /dev/null
rc=$?
got=$(grep -c '^% SZS status' "$TMP/out")
if [ $rc -ne 0 ] || [ "$got" -ne $((2 * n)) ]; then
  echo "  FAIL: one process over $n problems twice: exit $rc, $got of $((2 * n)) answers"
  echo "INPROC REPEAT FAILED"
  exit 1
fi
grep '^% SZS status' "$TMP/out" | awk '{print $4, $6}' > "$TMP/st"
head -n "$n" "$TMP/st" > "$TMP/first"
tail -n "$n" "$TMP/st" > "$TMP/second"
# A problem the first pass decided must get the same answer again; one it
# left undecided near the wall may go either way.
paste -d' ' "$TMP/first" "$TMP/second" |
  awk '$1 ~ /^(Theorem|Unsatisfiable|Satisfiable|CounterSatisfiable|ContradictoryAxioms)$/ && $1 != $3' > "$TMP/diff"
# At this wall a few proofs end within milliseconds of their lane's slice, so
# a lost answer may be the clock's doing.  Up to three are asked again with
# room to spare, after ten decided predecessors and twice in one process; state left by a call still shows there.  A contradicting answer
# is never excused.
undecided='^(Timeout|GaveUp|ResourceOut)$'
if [ -s "$TMP/diff" ] && [ "$(wc -l < "$TMP/diff")" -le 3 ] &&
   awk -v u="$undecided" '$3 !~ u { bad = 1 } END { exit bad }' "$TMP/diff"; then
  : > "$TMP/still"
  while read -r want file rest; do
    before=()
    while read -r f; do
      before+=("$f")
    done < <(awk -v f="$file" -v u="$undecided" '$2 == f { exit } $1 !~ u { print $2 }' "$TMP/first" | tail -n 10)
    "$INPROC" --wall=15 "${before[@]}" "$file" "$file" 2> /dev/null |
      grep '^% SZS status' | tail -n 2 | awk '{print $4}' | sort -u > "$TMP/again"
    if [ "$(cat "$TMP/again")" = "$want" ]; then
      echo "  ok: $file: $want twice at a 15 s wall (lost once at 5 s)"
    else
      echo "$want $file $rest" >> "$TMP/still"
    fi
  done < "$TMP/diff"
  mv "$TMP/still" "$TMP/diff"
fi
if [ -s "$TMP/diff" ]; then
  echo "  FAIL: the second pass answers differently (first, file, second):"
  sed 's/^/    /' "$TMP/diff"
  echo "INPROC REPEAT FAILED"
  exit 1
fi
decided=$(awk '$1 ~ /^(Theorem|Unsatisfiable|Satisfiable|CounterSatisfiable|ContradictoryAxioms)$/' "$TMP/first" | wc -l)
echo "  ok: $n problems twice in one process, the $decided decided ones answered the same"
echo "INPROC REPEAT OK"
