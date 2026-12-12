#!/usr/bin/env bash
# The naming fixture from test_atp_clausifier_reload.c uses both named axioms.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/input" <<'PROBLEM'
fof(a1, axiom, ![X]: (p(X) | (q1(X) & q2(X) & q3(X)) | (r1(X) & r2(X) & r3(X)))).
fof(a2, axiom, ![X]: ((a(X) | b(X)) <=> (c(X) & (d(X) | e(X))))).
fof(a3, axiom, ~p(k)).
fof(a4, axiom, ~r2(k)).
fof(a5, axiom, a(k)).
fof(goal, conjecture, q3(k) & c(k)).
PROBLEM
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_ATP_FOF_VNM=0 THVM_ATP_FOF_NM=16
decode() {
  uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec "dis+1_1_av=off$1"
}
run() {
  local name=$1
  THVM_TPTP_LANE="$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
base=$(decode '')
run ordinary "$base"
for opts in 'nm=2' 'newcnf=on:nm=2' 'nm=0' 'newcnf=on:nm=0' 'newcnf=on'; do
  case $opts in
    nm=2) mode=2; limit=2 ;;
    newcnf=on:nm=2) mode=3; limit=2 ;;
    nm=0) mode=2; limit=0 ;;
    newcnf=on:nm=0) mode=3; limit=0 ;;
    newcnf=on) mode=3; limit=8 ;;
  esac
  name=$mode-$limit
  run "$name" "$(decode ":$opts")"
  grep -q "^tptp load cnf=$mode nm=$limit " "$tmp/$name.trace"
  run "$name-direct" "$base,cnf=$mode,nm=$limit"
  cmp "$tmp/$name.search" "$tmp/$name-direct.search"
  cmp "$tmp/$name.proof" "$tmp/$name-direct.proof"
done
for name in 2-2 3-2; do
  grep -q 'inference(definition_folding' "$tmp/$name.proof"
done
grep -q 'inference(definition_half' "$tmp/2-2.proof"
if grep -q 'inference(definition_folding' "$tmp/2-0.proof" "$tmp/3-0.proof"; then
  exit 1
fi
# The saved naming example has a constant inside the first disjunct.
sed 's/(p(X) |/((p(X) \& $true) |/' "$tmp/input" > "$tmp/constants"
mv "$tmp/constants" "$tmp/input"
for mode in 2 3; do
  lane="cfg:select=9,avatar=1,sup=1,fsr=1,cnf=$mode,nm=2"
  THVM_ATP_FOF_NAMING_REPLAY=0 run "normal-$mode" "$lane"
  THVM_ATP_FOF_NAMING_REPLAY=1 run "replay-$mode" "$lane"
  grep '^fof(f0_ennf,' "$tmp/normal-$mode.proof" | grep -Fq '(p(X) & $true)'
  grep '^fof(f0_ennf,' "$tmp/replay-$mode.proof" | grep -Fq '(r3(X) & (r2(X) & r1(X)))'
  grep -q '^fof(f0_nm,.*inference(definition_folding' "$tmp/replay-$mode.proof"
done
# Classic naming folds the constant first. NewCNF expands it later.
grep '^fof(f0_ennf,' "$tmp/replay-2.proof" | grep -Fq '| p(X)'
grep '^fof(f0_ennf,' "$tmp/replay-3.proof" | grep -Fq '($true & p(X))'
echo 'inproc decoded clausifiers: ok'
