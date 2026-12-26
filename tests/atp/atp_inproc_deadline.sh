#!/bin/bash
# The portfolio ends at its wall. On SWV556-1.010 at 5 s the completion lane
# ueq-wm is expanding goal terms of thousands of symbols when its slot ends,
# and one expansion used to run on for a second.
#
# Usage: tests/atp/atp_inproc_deadline.sh [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
input=$root/tests/atp/data/deadline/SWV556-1.010.p
# The completion lanes take Horn clauses, so the second input turns the one
# clause of SWV556-1.010 that is not.
sed 's/^    | select(store(A,I,E),J) = select(A,J) ) )/    | select(store(A,I,E),J) != select(A,J) ) )/' "$input" > "$tmp/horn.p"
[ "$(diff "$input" "$tmp/horn.p" | grep -c '^>')" = 1 ]
for f in "$input" "$tmp/horn.p"; do
  start=$(date +%s%N)
  THVM_ATP_SCHED_MAX_PAR=1 timeout 20 "$solver" --wall=5 "$f" > /dev/null 2>&1 || true
  ms=$((($(date +%s%N) - start) / 1000000))
  if [ "$ms" -gt 5600 ]; then
    echo "$f ran $ms ms at a wall of 5 s" >&2
    exit 1
  fi
done
echo 'atp_inproc_deadline: ok'
