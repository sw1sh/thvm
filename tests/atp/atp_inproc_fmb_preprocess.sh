#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400
run() {
  THVM_TPTP_LANE="$2" "$solver" --wall=3 --proof "$3" > "$tmp/$1.out" 2> "$tmp/$1.trace"
}
cat > "$tmp/erd.p" <<'P'
fof(ax,axiom,![X]:(X=c => q(X))).
fof(other,axiom,~q(d)).
P
cat > "$tmp/unused.p" <<'P'
fof(d,axiom,![X]:(p(X) <=> X=a)).
fof(ax,axiom,a != b).
P
run erd fmb "$tmp/erd.p"
run without fmb:erd=off "$tmp/erd.p"
grep -q 'equality resolution with deletion on 1 clause' "$tmp/erd.trace"
if grep -q 'equality resolution with deletion' "$tmp/without.trace"; then exit 1;fi
grep -q '^fmb frontend 2 clauses' "$tmp/without.trace"
run ordinary fmb "$tmp/unused.p"
grep -q 'unused predicate definition(s) removed' "$tmp/ordinary.trace"
spec=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec \
  'fmb+10_1_sil=64000:erd=off:updr=off:random_seed=2055790911:fmbsr=1.3:i=865:ins=25_145')
test "$spec" = fmb:sr=1.3,erd=off,updr=off
run kept "$spec" "$tmp/unused.p"
if grep -q 'unused predicate definition(s) removed' "$tmp/kept.trace"; then exit 1;fi
grep -q '^fmb frontend 3 clauses' "$tmp/kept.trace"
for name in without kept; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$name.out"
  grep -q '^fmb size 2 .*r=1' "$tmp/$name.trace"
done
for ratio in 1.3 1.7; do
  run "$ratio" "fmb:as=function,sr=$ratio" "$here/data/fmb/five_distinct.p"
  grep -q '^% SZS status Satisfiable ' "$tmp/$ratio.out"
  grep -q '^fmb size 5 .*r=1' "$tmp/$ratio.trace"
  test "$(awk '/^tff\(c[1-5]_definition/ {print $NF}' "$tmp/$ratio.out" | sort -u | wc -l)" -eq 5
done
grep -q '^fmb constants size 2 prefix 2 canonical 1$' "$tmp/1.3.trace"
grep -q '^fmb constants size 3 prefix 3 canonical 2$' "$tmp/1.3.trace"
grep -q '^fmb constants size 4 prefix 5 canonical 6$' "$tmp/1.3.trace"
grep -q '^fmb constants size 2 prefix 3 canonical 2$' "$tmp/1.7.trace"
grep -q '^fmb constants size 3 prefix 5 canonical 5$' "$tmp/1.7.trace"
run mixed fmb:sr=1.3 "$here/data/fmb/five_distinct.p"
grep -q '^% SZS status Satisfiable ' "$tmp/mixed.out"
grep -q '^fmb ms [0-9]*:.*=5 .*r=1' "$tmp/mixed.trace"
grep -q '^fmb ms constants ratio10 13 ' "$tmp/mixed.trace"
for bad in sr= sr=4.1 sr=0.0 sr=1.22 sr=1,sr=1 erd=off,erd=off updr=off,updr=off;do
  run invalid "fmb:$bad" "$tmp/erd.p"
  grep -q '^% SZS status Error ' "$tmp/invalid.out"
done
echo 'FMB preprocessing and symmetry ratios passed'
