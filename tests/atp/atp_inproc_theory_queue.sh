#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/theory-queue.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=512
export THVM_HEAP_CELLS=1048576 THVM_BOOK_CELLS=65536
export THVM_ATP_TYPED_PROOF=1 THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0
export THVM_PROOFCHECK_WALL=8
cp "$fixture" "$stage/input"

cli=(--szs --wall=8 --fol-sq=thsq=on:thsqd=64:thsqc=16
     --fof-sup=1 --fof-sup-only=sup-av --fol-avatar=1 --fol-fde=1 --tfa-axioms=1)
for capture in on off; do
  proof=()
  if [ "$capture" = on ]; then
    proof=(--proof)
  fi
  timeout 12 "$checker" "${cli[@]}" "${proof[@]}" "$stage/input" \
    >"$stage/cli-$capture.out" 2>"$stage/cli-$capture.log"
  grep -q '^% SZS status Theorem ' "$stage/cli-$capture.out"
  grep '^\[TSQ\]' "$stage/cli-$capture.log" >"$stage/cli-$capture.queue"
done
grep -q '^% SZS output start ' "$stage/cli-on.out"
! grep -q '^% SZS output start ' "$stage/cli-off.out"
diff -u "$stage/cli-on.queue" "$stage/cli-off.queue"
grep -Eq '^\[TSQ\] input id=[0-9]+ source=4 theory=0 rewritten=1$' "$stage/cli-on.queue"
grep -Eq '^\[TSQ\] input id=[0-9]+ source=[0-9]+ theory=1 rewritten=0$' "$stage/cli-on.queue"
grep -Eq '^\[TSQ\] pick id=[0-9]+ thsq=1:63$' "$stage/cli-on.queue"

sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/cli-on.out" >"$stage/cli.proof.p"
timeout 12 "$checker" --check --szs "$stage/cli.proof.p" >"$stage/cli.check.log" 2>&1
grep -q '^% SZS status VerifiedGood ' "$stage/cli.check.log"
sed '/^tff(c_bound,/s/\$less(a,c)/$less(c,a)/' "$fixture" >"$stage/input"
THVM_PROOFCHECK_DBG=1 timeout 12 "$checker" --check --szs "$stage/cli.proof.p" \
  >"$stage/cli.changed.log" 2>&1
grep -q '^% SZS status Unknown ' "$stage/cli.changed.log"
grep -Fq 'rule=file verdict=UNKNOWN' "$stage/cli.changed.log"
cp "$fixture" "$stage/input"

cfg='cfg:select=6,bd_mode=0,avatar=1,sup=1,smt=1,tha=2,awr=1:1,norm_ineq=1,vpp.fde=1,thsqd=64,thsqc=16'
for sq in on off; do
  THVM_TPTP_LANE="$cfg,thsq=$sq" timeout 12 "$solver" --proof --wall=8 "$stage/input" \
    >"$stage/inproc-$sq.out" 2>"$stage/inproc-$sq.log"
  grep -q '^% SZS status Theorem ' "$stage/inproc-$sq.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/inproc-$sq.out" \
    >"$stage/inproc-$sq.proof.p"
  timeout 12 "$checker" --check --szs "$stage/inproc-$sq.proof.p" \
    >"$stage/inproc-$sq.check.log" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$stage/inproc-$sq.check.log"
  sed -n 's/^tptp lane cfg .* steps \([0-9][0-9]*\) r=.*/\1/p' "$stage/inproc-$sq.log" \
    >"$stage/inproc-$sq.steps"
  test -s "$stage/inproc-$sq.steps"
done
grep -Eq '^\[TSQ\] input id=[0-9]+ source=4 theory=0 rewritten=1$' "$stage/inproc-on.log"
grep -Eq '^\[TSQ\] input id=[0-9]+ source=[0-9]+ theory=1 rewritten=0$' "$stage/inproc-on.log"
grep -q '^\[TSQ\] pick ' "$stage/inproc-on.log"
! grep -q '^\[TSQ\]' "$stage/inproc-off.log"
diff -u "$stage/inproc-on.steps" "$stage/inproc-off.steps"
echo 'theory split queue provenance and replay: ok'
