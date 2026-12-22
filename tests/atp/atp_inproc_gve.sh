#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/uwa
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1
export THVM_ATP_FOF_SAT=120
cfg=cfg:select=0,sup=1,avatar=0,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,uwa_sup=1
cp "$fixture/input" "$stage/input"
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=5 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}

run ordinary ''
run force ,gve=1
cmp "$stage/ordinary.search" "$stage/force.search"
run off ,gve=3
run cautious ,gve=2
for name in force cautious off ordinary; do
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end Proof for input/p' "$stage/$name.out" > "$stage/$name.proof"
  if [ "$name" = off ]; then
    check off VerifiedGood 'step=p41 rule=evaluation verdict=VALID'
  else
    check "$name" VerifiedGood 'rule=gaussian_variable_elimination verdict=VALID'
  fi
done
cmp "$stage/ordinary.proof" "$stage/force.proof"
grep -q '^\[TG\] active: .*\[constrained_superposition 1,2\].*id:16,' "$stage/cautious.search"
grep -q '^\[TN\] new: .*\[gve 16\]' "$stage/cautious.search"
if grep -qE 'gaussian_variable_elimination|\[gve ' "$stage/off.out" "$stage/off.search"; then
  exit 1
fi
for name in force cautious; do
  sed '/inference(gaussian_variable_elimination,/s/\$sum(f(c),-1)/$sum(f(c),-2)/g' "$stage/$name.proof" > "$stage/bad_$name.proof"
  check "bad_$name" Unknown 'rule=gaussian_variable_elimination verdict=UNKNOWN'
done
sed '/^tff(p41,/s/f(c),-1/f(c),-2/' "$stage/off.proof" > "$stage/changed.proof"
check changed Unknown 'step=p41 rule=evaluation verdict=UNKNOWN'
sed '/^tff(p41,/s/theory(arithmetic)/theory(equality)/' "$stage/off.proof" > "$stage/attribution.proof"
check attribution Unknown 'step=p41 rule=evaluation verdict=UNKNOWN'
sed '/^tff(p41,/s/\[p40,/[p16,/' "$stage/off.proof" > "$stage/parent.proof"
check parent Unknown 'step=p41 rule=evaluation verdict=UNKNOWN'
echo 'Gaussian variable elimination modes passed'
