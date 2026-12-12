#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_GS
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,discount=1,sp=0,bs_off=1,nwc10=10
check() {
  timeout 14 "$checker" --check --szs "$tmp/$1.proof" > "$tmp/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$tmp/$1.check"
}
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  check "$name" VerifiedGood
}
cp "$here/data/inproc_lanes/global_subsumption.p" "$tmp/input"
run ordinary ''
run disabled ',gs=0'
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
run enabled ',gs=1'
grep -Fq '$false, inference(global_subsumption,' "$tmp/enabled.proof"
if grep -q '^\[TG\] active:' "$tmp/enabled.search"; then exit 1; fi
THVM_FOL_GS=1 run env ''
cmp "$tmp/enabled.proof" "$tmp/env.proof"
cmp "$tmp/enabled.search" "$tmp/env.search"
run no_binary ',gs=1,no_br=1'
cmp "$tmp/enabled.proof" "$tmp/no_binary.proof"
sed '/inference(global_subsumption,/s/, c[0-9][0-9]*\])/\])/' "$tmp/enabled.proof" > "$tmp/missing.proof"
if cmp -s "$tmp/missing.proof" "$tmp/enabled.proof"; then exit 1; fi
check missing 'VerifiedBad|Unknown'
sed 's/~p(a) | r(a)/~p(a) | r(b)/' "$tmp/input" > "$tmp/changed"
cp "$tmp/changed" "$tmp/input"
cp "$tmp/enabled.proof" "$tmp/altered.proof"
check altered 'VerifiedBad|Unknown'
for bad in -1 2 256 on; do
  THVM_TPTP_LANE="$cfg,gs=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
sed '1,3{s/axiom, /axiom, ![X]: /;s/(a)/(X)/g;}' "$here/data/inproc_lanes/global_subsumption.p" > "$tmp/input"
run quantified ',gs=1'
grep -Fq 'q(X0) | s(X0), inference(global_subsumption, [status(thm)], [c2, c1, c0])' "$tmp/quantified.proof"
cp "$tmp/quantified.proof" "$tmp/replay.proof"
THVM_FOL_GS=1 check replay VerifiedGood
if grep -q '^\[TN\].*\[global_subsumption ' "$tmp/replay.check"; then exit 1; fi
for id in c0 c1; do
  sed "/q(X0) | s(X0), inference(global_subsumption,/s/, $id//" "$tmp/quantified.proof" > "$tmp/without-$id.proof"
  check "without-$id" 'VerifiedBad|Unknown'
done
sed '/inference(global_subsumption,/s/q(X0) | s(X0)/s(X0)/' "$tmp/quantified.proof" > "$tmp/stronger.proof"
check stronger 'VerifiedBad|Unknown'
echo 'inproc global subsumption: ok'
