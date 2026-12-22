#!/usr/bin/env bash
# Direct ground comparison, plus a two-literal transformation under a guard.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
data=$root/tests/atp/data/tfa
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=100 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:avatar=0,sup=1,tha=1,gve=3,tfa_simple=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -12 "$stage/$1.check"; exit 1; }
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" >"$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" >"$stage/$1.proof"
  check "$1" VerifiedGood
}
cp "$data/cancellation.p" "$stage/input"
run default ''
run off ,canc=0
cmp "$stage/default.proof" "$stage/off.proof"
cmp "$stage/default.search" "$stage/off.search"
if grep -q 'cancellation' "$stage/off.proof"; then
  exit 1
fi
run force ,canc=1
run cautious ,canc=2
for mode in force cautious; do
  grep -Fq 'inference(cancellation, [status(thm)], [c0, theory(arithmetic)])' "$stage/$mode.proof"
  grep -Fq '[cancellation ' "$stage/$mode.search"
done
THVM_TPTP_LANE="$cfg,canc=3" timeout 9 "$solver" --wall=4 "$stage/input" >"$stage/invalid" 2>&1 || true
grep -q '^% SZS status Error ' "$stage/invalid"

fixture=$data/native_replay/cancellation
mutate() {
  sed "$2" "$fixture/input" >"$stage/input"
  sed "$3" "$fixture/proof.p" >"$stage/$1.proof"
  if cmp -s "$fixture/input" "$stage/input" && cmp -s "$fixture/proof.p" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/valid.proof"
check valid VerifiedGood
# Keep the downstream resolution chain consistent with the bad result.
mutate coefficient 's/product(2,x)/product(3,x)/g' 's/product(2,x)/product(3,x)/g'
mutate order 's/less(x,y)/less(y,x)/g' 's/less(x,y)/less(y,x)/g'
mutate guard '' '/^tff(d,/s/p | //'
mutate sign '' '/^tff(d,/s/0 !=/0 =/'
mutate original 's/product(5,x)/product(6,x)/' ''
mutate parent '' '/^tff(d,/s/f0,/f1,/'
mutate theory '' 's/theory(arithmetic)/theory(equality)/'
mutate missing '' 's/,theory(arithmetic)//'
mutate role '' '/^tff(d,/s/plain/axiom/'
mutate status '' '/^tff(d,/s/status(thm)/status(esa)/'
mutate rule '' 's/cancellation/unrecognized/'
echo 'PASS ground cancellation off, force, cautious and guarded replay'
