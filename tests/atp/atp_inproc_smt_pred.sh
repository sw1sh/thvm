#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1
fixture=$root/tests/atp/data/tfa/smt-predicate.p
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search" || true
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}
reject() {
  sed "$2" "$stage/enabled.proof" > "$stage/$1.proof"
  check "$1" Unknown "rule=$3 verdict=UNKNOWN"
}
cp "$fixture" "$stage/input"
run default ''
run off ,smt_pred=0
cmp "$stage/default.search" "$stage/off.search"
test ! -s "$stage/default.proof"
run enabled ,smt_pred=1
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model arithmetic conflict: step=0 .*core .*(passive)' "$stage/enabled.trace"
check enabled VerifiedGood 'rule=arithmetic_tautology verdict=VALID'
grep -q 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/enabled.check"
reject gap '/inference(arithmetic_tautology,/s/,1),c)/,2),c)/' arithmetic_tautology
reject parity '/inference(arithmetic_tautology,/s/2,p/3,p/' arithmetic_tautology
reject odd '/inference(arithmetic_tautology,/s/!= \$product(2,p)/!= $sum($product(2,p),1)/' arithmetic_tautology
reject endpoint '/inference(arithmetic_tautology,/s/c = /p = /' arithmetic_tautology
reject swapped '/inference(arithmetic_tautology,/s/\$less(c,\$product(2,d))/$less($product(2,d),c)/' arithmetic_tautology
reject attribution '/inference(arithmetic_tautology,/s/theory(arithmetic)/theory(equality)/' arithmetic_tautology
reject citation '/inference(theory_tautology_sat_conflict,/s/theory(equality)/theory(arithmetic)/' theory_tautology_sat_conflict
reject predicate '/inference(theory_tautology_sat_conflict,/s/mark(c)/mark(p)/' theory_tautology_sat_conflict
reject sign '/inference(theory_tautology_sat_conflict,/s/~ (mark(c))/mark(c)/' theory_tautology_sat_conflict
reject equation '/inference(theory_tautology_sat_conflict,/s/c != /c = /' theory_tautology_sat_conflict
reject missing_parent '/inference(resolution,/s/, c3]/]/' resolution
sed '/^tff(even,/s/2,p/3,p/' "$fixture" > "$stage/input"
cp "$stage/enabled.proof" "$stage/altered.proof"
check altered Unknown 'rule=file verdict=UNKNOWN'
for name in even lower upper; do
  sed "/^tff($name,/d" "$fixture" > "$stage/input"
  run "$name" ,smt_pred=1
  grep -q 'tptp lane cfg ' "$stage/$name.trace"
  if grep -Eq 'status (Theorem|Unsatisfiable|Error)' "$stage/$name.out" ||
     grep -q 'model arithmetic conflict:' "$stage/$name.trace"; then
    exit 1
  fi
done
cp "$root/tests/atp/data/tfa/smt-power.p" "$stage/input"
run power ,uwa_sup=1,uwa_unit=1,smt_pred=1
grep -q '^% SZS status Theorem ' "$stage/power.out"
test "$(grep -c 'model arithmetic conflict:' "$stage/power.trace")" -eq 3
check power VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
test "$(grep -c 'rule=constrained_superposition verdict=VALID' "$stage/power.check")" -eq 2
test "$(grep -c 'rule=arithmetic_tautology verdict=VALID' "$stage/power.check")" -eq 3
grep -q 'rule=gaussian_variable_elimination verdict=VALID' "$stage/power.check"
grep -q 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/power.check"
for id in ssp0 ssp1 sct0 sct1 sct2; do
  sed -e "/inference(avatar_sat_refutation,/s/$id, //" \
      -e "/inference(avatar_sat_refutation,/s/, $id//" "$stage/power.proof" > "$stage/omit.proof"
  check omit Unknown 'rule=avatar_sat_refutation verdict=UNKNOWN'
done
sed '/1 != c.*inference(arithmetic_tautology,/s/1 != c/0 != c/' "$stage/power.proof" > "$stage/order.proof"
check order Unknown 'rule=arithmetic_tautology verdict=UNKNOWN'
sed '/0 = f(c).*inference(arithmetic_tautology,/s/f(c),-1/f(c),-2/' "$stage/power.proof" > "$stage/range.proof"
check range Unknown 'rule=arithmetic_tautology verdict=UNKNOWN'
echo 'inproc integer predicate congruence: ok'
