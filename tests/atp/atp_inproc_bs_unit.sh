#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_BS THVM_FOL_FS
cp "$here/data/inproc_lanes/unit_backward_subsumption.p" "$tmp/input"
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,discount=1,sp=0,nwc10=10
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
run full ''
run off ',bs_off=1'
run unit ',bs_unit=1'
for id in 2,0 5,3; do
  grep -Fq "[resolve $id]" "$tmp/off.search"
  if grep -Fq "[resolve $id]" "$tmp/full.search"; then exit 1; fi
done
grep -Fq '[resolve 2,0]' "$tmp/unit.search"
if grep -Fq '[resolve 5,3]' "$tmp/unit.search"; then exit 1; fi
cmp "$tmp/unit.proof" "$tmp/off.proof"
cmp "$tmp/unit.proof" "$tmp/full.proof"
for mode in 2 unit_only; do
  THVM_FOL_BS=$mode run env ''
  cmp "$tmp/unit.search" "$tmp/env.search"
  THVM_FOL_BS=$mode run disabled ',bs_off=1'
  cmp "$tmp/off.search" "$tmp/disabled.search"
done
THVM_FOL_BS=0 run disabled ',bs_unit=1'
cmp "$tmp/off.search" "$tmp/disabled.search"
THVM_FOL_INDEX=0 run scan ',bs_unit=1'
cmp "$tmp/unit.search" "$tmp/scan.search"
for bad in -1 2 256 on 1,bs_off=1 1,fs_off=1 0,bs_off=2 1,bs_off=256; do
  THVM_TPTP_LANE="$cfg,bs_unit=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc unit backward subsumption: ok'
