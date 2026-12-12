#!/usr/bin/env bash
# Usage: tests/atp/atp_inproc_fmb_start.sh [bin/tptp_inproc]
set -euo pipefail
inproc=${1:-bin/tptp_inproc}
fixture=$(cd "$(dirname "$0")" && pwd)/data/fmb/size2.p
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=2048

run() {
  THVM_TPTP_LANE="$2" "$inproc" --wall=5 --proof "$3" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}

run default fmb "$fixture"
run start3 fmb:ss=3 "$fixture"
decoder=$(cd "$(dirname "$0")/../.." && pwd)/tools/casc/vstrat.py
named=$(uv run --offline --no-project python -B "$decoder" spec fmb+10_1_sil=64000:random_seed=3878815347:i=22061:nm=2:gsp=on_137)
explicit=$(uv run --offline --no-project python -B "$decoder" spec fmb+10_1_fmbss=3)
test "$named" = fmb:cnf=2,nm=2
run named "$named" "$fixture"
run explicit "$explicit" "$fixture"
cmp "$tmp/default.out" "$tmp/named.out"
cmp "$tmp/start3.out" "$tmp/explicit.out"
grep -q '^fmb size 2 ' "$tmp/named.trace"
grep -q '^fmb size 3 ' "$tmp/explicit.trace"
run max fmb:ss=64 "$fixture"
for arm in default start3 max; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$arm.out"
done
grep -q "'fmb_\$i_2'" "$tmp/default.out"
grep -q "'fmb_\$i_3'" "$tmp/start3.out"
grep -q "'fmb_\$i_64'" "$tmp/max.out"
test "$(awk '/^fmb size / {print $3}' "$tmp/default.trace")" = $'1\n2'
test "$(awk '/^fmb size / {print $3}' "$tmp/start3.trace")" = 3
test "$(awk '/^fmb size / {print $3}' "$tmp/max.trace")" = 64
test "$(grep -c '^fmb skip ' "$tmp/start3.trace")" = 2
test "$(grep -c '^fmb skip ' "$tmp/max.trace")" = 63

for invalid in 0 65 -1 3x 99999999999999999999; do
  run invalid "fmb:ss=$invalid" "$fixture"
  grep -q '^% SZS status Error ' "$tmp/invalid.out"
  if grep -q '^fmb ' "$tmp/invalid.trace"; then exit 1; fi
done

awk 'BEGIN {
  printf "cnf(pos,axiom,p(a"; for (i = 1; i < 22; i++) printf ",a"; print "))."
  printf "cnf(neg,axiom,~p(b"; for (i = 1; i < 22; i++) printf ",b"; print "))."
}' > "$tmp/budget.p"
run budget fmb:ss=3 "$tmp/budget.p"
grep -q '^% SZS status Timeout ' "$tmp/budget.out"
grep -q '^fmb bound 2 table-cells ' "$tmp/budget.trace"
if grep -Eq '^fmb (size|ms|revisit) ' "$tmp/budget.trace"; then exit 1; fi
echo 'inproc FMB start size: ok'
