#!/usr/bin/env bash
# Independent checks on the emitted operation tables and all source instances.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_LANE=fmb:cells=all THVM_ATP_RSS_ABORT_MB=1400
export THVM_ATP_SCHED_MAX_PAR=1
check() {
  uv run --offline --no-project python -B "$here/check_fmb_lattice.py" "$input" "$1"
}
for p in LAT101 LAT122; do
  input="$here/data/inproc_fmb/$p-1.p"
  for reuse in 0 1; do
    key="$tmp/$p-$reuse"
    THVM_FMB_CDCL_REUSE=$reuse "$solver" --proof --wall=12 "$input" > "$key.out" 2> "$key.trace"
    grep -q '^% SZS status Satisfiable ' "$key.out"
    grep -Eq '^fmb symmetry size [0-9]+ offdiag [1-9]' "$key.trace"
    grep -q "^fmb cdcl uniform reuse=$reuse " "$key.trace"
    check "$key.out"
  done
  sed "s/meet('fmb_\\\$i_1','fmb_\\\$i_1') = 'fmb_\\\$i_1'/meet('fmb_\$i_1','fmb_\$i_1') = 'fmb_\$i_2'/" \
    "$key.out" > "$tmp/mutated"
  if check "$tmp/mutated" > "$tmp/refusal" 2>&1; then exit 1; fi
  grep -q 'violated idempotence_of_meet' "$tmp/refusal"
done
grep -Eq '^fmb cdcl uniform reuse=1 .*hits=[1-9]' "$tmp/LAT122-1.trace"
