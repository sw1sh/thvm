#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1,uwa_sup=1,uwa_unit=1,smt_pred=1
fixture=$root/tests/atp/data/tfa/smt-bounds.p
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}
cp "$fixture" "$stage/input"
run default ''
run off ,bound_res=0
cmp "$stage/default.search" "$stage/off.search"
test ! -s "$stage/default.proof"
run enabled ,bound_res=1
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
check enabled VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
grep -Fq '~ ($less(1,c)) | ~ ($less(c,0))' "$stage/enabled.proof"
grep -Fq 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/enabled.check"
grep -Fq 'rule=gaussian_variable_elimination verdict=VALID' "$stage/enabled.check"
sed '/~ (\$less(1,c)) | ~ (\$less(c,0))/s/\$less(c,0)/$less(c,3)/' "$stage/enabled.proof" > "$stage/gap.proof"
check gap Unknown 'rule=arithmetic_tautology verdict=UNKNOWN'
sed '/inference(resolution,.*\[c6, /s/div1(c,2)/div1(f(c),2)/' "$stage/enabled.proof" > "$stage/wrong.proof"
check wrong Unknown 'rule=resolution verdict=UNKNOWN'
sed '/inference(resolution,.*\[c5, /s/c5, /c6, /' "$stage/enabled.proof" > "$stage/wrong_source.proof"
check wrong_source Unknown 'rule=resolution verdict=UNKNOWN'
sed '/^tff(lower,/s/,1),X/,2),X/' "$fixture" > "$stage/input"
cp "$stage/enabled.proof" "$stage/altered.proof"
check altered Unknown 'rule=file verdict=UNKNOWN'
for name in lower upper nonunit; do
  sed "/^tff($name,/d" "$fixture" > "$stage/input"
  run "$name" ,bound_res=1
  grep -q '^% SZS status Timeout ' "$stage/$name.out"
done
sed '/^tff(nonunit,/s/\$less(1,c)/$less(c,1)/' "$fixture" > "$stage/input"
run weak ,bound_res=1
grep -q '^% SZS status Timeout ' "$stage/weak.out"

quant=$root/tests/atp/data/tfa/native_replay/sww-power
cp "$quant/input" "$stage/input"
run quantified ,bound_res=1
grep -q '^% SZS status Theorem ' "$stage/quantified.out"
check quantified VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
grep -Fq 'step=f3_sk rule=skolemisation verdict=VALID' "$stage/quantified.check"
test "$(grep -c 'rule=constrained_superposition verdict=VALID' "$stage/quantified.check")" -eq 2
for c in c2 c3; do
  grep -F 'inference(resolution,' "$stage/quantified.proof" | grep -Fq "[$c, "
done
sed '/inference(resolution,.*\[c2, /s/\[c2, /[/' "$stage/quantified.proof" > "$stage/omitted.proof"
check omitted Unknown 'rule=resolution verdict=UNKNOWN'
sed '/^tff(definition,/s/power1(2,/power1(3,/' "$quant/input" > "$stage/input"
cp "$stage/quantified.proof" "$stage/definition.proof"
check definition Unknown 'step=f3 rule=file verdict=UNKNOWN'
echo 'inproc integer bound resolution: ok'
