#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_LSD
cfg=cfg:select=24,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,discount=1,sp=1,bs_off=1,nwc10=10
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
awk 'BEGIN {
  print "fof(start,axiom,![X]:p(f(X)))."
  for (i=1;i<=102;i++) printf "fof(rule%d,axiom,(~p(f(b%d)) | ~q(b%d))).\n",i,i,i
  print "fof(goal,conjecture,~q(b102))."
}' > "$tmp/input"
run ordinary ''
run disabled ',lsd=0'
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
for delay in 0 10 100 102; do
  run "$delay" ",lsd=$delay"
  awk -v n="$delay" '/^\[TG\] active: .* \| / {
    i++
    want = i<=n ? "~p(f(b" i "))" : "~q(b" i ")"
    if ($4 != want) exit 1
  } END { if (i != 102) exit 1 }' "$tmp/$delay.search"
done
grep -Fq '~p(f(b102)), inference(resolution, [status(thm)], [c103, c102])' "$tmp/100.proof"
grep -Fq '~q(b102), inference(resolution, [status(thm)], [c102, c0])' "$tmp/102.proof"
for extra in select=23 rev_pol=1 vorder=1; do
  run alt ",lsd=100,$extra"
  grep -q '^\[TG\] active: .* ~p(f(b100)) | ~q(b100) ' "$tmp/alt.search"
  grep -q '^\[TG\] active: .* ~q(b101) | ~p(f(b101)) ' "$tmp/alt.search"
done
for bad in lsd=-1 lsd=2147483648 lsd=on select=9,lsd=10; do
  THVM_TPTP_LANE="$cfg,$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc lookahead delay: ok'
