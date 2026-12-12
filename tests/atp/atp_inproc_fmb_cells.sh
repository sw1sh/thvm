#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
data=$(cd "$(dirname "$0")" && pwd)/data/fmb
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400
run() {
  THVM_TPTP_LANE="$2" "$solver" --wall=3 --proof "$data/binary_cells.p" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}
run default fmb
run cells fmb:cells=all
run start fmb:ss=4,cells=all
for key in default cells start; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$key.out"
  grep -q '^fmb size 4 .* r=1$' "$tmp/$key.trace"
  test "$(grep -c "^tff('declare_\\\$i" "$tmp/$key.out")" = 4
done
if grep -q '^fmb symmetry ' "$tmp/default.trace"; then exit 1; fi
grep -q '^fmb symmetry size 4 offdiag 2$' "$tmp/cells.trace"
test "$(grep -c '^fmb skip ' "$tmp/start.trace")" = 3
# Other table entries are unconstrained and can depend on previous sizes.
for key in cells start; do
  tr -d ' &' < "$tmp/$key.out" > "$tmp/table"
  grep -Fxq "tff(a_definition,axiom,a='fmb_\$i_1')." "$tmp/table"
  grep -Fxq "tff(b_definition,axiom,b='fmb_\$i_2')." "$tmp/table"
  for i in 1 2 3 4; do
    grep -Fxq "f('fmb_\$i_$i','fmb_\$i_$i')='fmb_\$i_$i'" "$tmp/table"
  done
  grep -Fxq "f('fmb_\$i_1','fmb_\$i_2')='fmb_\$i_3'" "$tmp/table"
  grep -Fxq "f('fmb_\$i_2','fmb_\$i_1')='fmb_\$i_4'" "$tmp/table"
  test "$(grep -c '^f(' "$tmp/table")" = 16
done
for bad in cells= cells=none cells=allx cells=all,cells=all; do
  run invalid "fmb:$bad"
  grep -q '^% SZS status Error ' "$tmp/invalid.out"
done
echo 'FMB binary cell ordering passed'
