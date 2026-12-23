#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_FSD THVM_FOL_BSD
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,bs_off=1,nwc10=10
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
cp "$here/data/inproc_lanes/subsumption_demodulation.p" "$tmp/input"
run ordinary ''
run disabled ',fsd=0'
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
if grep -q 'subsumption_demodulation' "$tmp/ordinary.proof"; then exit 1; fi
run enabled ',fsd=1'
grep -Fq 'p(a) | q(h(a)), inference(subsumption_demodulation, [status(thm)], [c0, c1])' "$tmp/enabled.proof"
THVM_FOL_INDEX=0 run scan ',fsd=1'
cmp "$tmp/enabled.proof" "$tmp/scan.proof"
run discount ',discount=1,fsd=1'
grep -q 'inference(subsumption_demodulation,' "$tmp/discount.proof"
# A term of 17 arguments is rebuilt in allocated scratch.
wide=$(printf ',a%.0s' {1..16})
sed "s/h(f(\([aX]\)))/h(f(\1)$wide)/g; s/h(\([aX]\))/h(\1$wide)/g" "$tmp/input" > "$tmp/wide"
mv "$tmp/input" "$tmp/narrow"
mv "$tmp/wide" "$tmp/input"
run wide ',fsd=1'
grep -q 'inference(subsumption_demodulation,' "$tmp/wide.proof"
mv "$tmp/narrow" "$tmp/input"
mkdir "$tmp/changed"
sed 's/f(X)=X/f(X)=b/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/enabled.proof" "$tmp/changed/proof"
timeout 14 "$checker" --check --szs "$tmp/changed/proof" > "$tmp/changed/check" 2>&1
grep -q '^% SZS status VerifiedBad ' "$tmp/changed/check"
for key in fsd bsd; do
  for bad in -1 2 256 on; do
    THVM_TPTP_LANE="$cfg,$key=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
    grep -q '^% SZS status Error ' "$tmp/bad.out"
  done
done
awk 'NR==1 {side=$0;next} NR==2 {print;print side;next} {print}' \
  "$here/data/inproc_lanes/subsumption_demodulation.p" > "$tmp/input"
run reverse ',discount=1,fsd=0'
run reversed_off ',discount=1,fsd=0,bsd=0'
cmp "$tmp/reverse.search" "$tmp/reversed_off.search"
cmp "$tmp/reverse.proof" "$tmp/reversed_off.proof"
if grep -q 'subsumption_demodulation' "$tmp/reverse.proof"; then exit 1; fi
run backward ',discount=1,fsd=0,bsd=1'
grep -Fq '[subsumption_demodulation 1,0]' "$tmp/backward.search"
grep -Fq 'p(a) | q(h(a)), inference(subsumption_demodulation, [status(thm)], [c1, c0])' "$tmp/backward.proof"
THVM_FOL_INDEX=0 run backwards_scan ',discount=1,fsd=0,bsd=1'
cmp "$tmp/backward.proof" "$tmp/backwards_scan.proof"
run otter ',discount=0,fsd=0,bsd=1'
grep -Fq 'inference(subsumption_demodulation, [status(thm)], [c1, c0])' "$tmp/otter.proof"
sed 's/f(X)=X/f(X)=b/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/backward.proof" "$tmp/changed/proof"
timeout 14 "$checker" --check --szs "$tmp/changed/proof" > "$tmp/changed/check" 2>&1
grep -q '^% SZS status VerifiedBad ' "$tmp/changed/check"
cp "$here/data/inproc_lanes/subsumption_demodulation_derived.p" "$tmp/input"
run derived ',fsd=1'
grep -Eq 'inference\(subsumption_demodulation, .*\[c0, p[0-9]+\]' "$tmp/derived.proof"
cat > "$tmp/input" <<'P'
cnf(side,axiom,(p(f(X)) | f(X)=X)).
cnf(target,axiom,(p(f(a)) | q(a))).
cnf(deny_p,axiom,~p(a)).
cnf(deny_q,axiom,~q(a)).
P
THVM_TPTP_LANE="$cfg,fsd=1" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/model.out" 2>&1
grep -q '^% SZS status Satisfiable ' "$tmp/model.out"
if grep -q 'subsumption_demodulation' "$tmp/model.out"; then exit 1; fi
echo 'inproc forward and backward subsumption demodulation: ok'
