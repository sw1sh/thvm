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
export THVM_ATP_FOF_SAT=30
cfg=cfg:select=0,sup=1,avatar=0,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1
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
run disabled ,uwa_sup=0
cmp "$stage/ordinary.search" "$stage/disabled.search"
if grep -Fq constrained_superposition "$stage/ordinary.search"; then exit 1; fi
run enabled ,uwa_sup=1
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/enabled.out" > "$stage/enabled.proof"
check enabled VerifiedGood 'rule=gaussian_variable_elimination verdict=VALID'
test "$(grep -c 'rule=constrained_superposition verdict=VALID' "$stage/enabled.check")" -eq 2
grep -Fq '0 != f(c)), inference(constrained_superposition,' "$stage/enabled.proof"
parent=$(sed -nE '/\$sum.*inference\(constrained_superposition,/s/^tff\(([^,]+),.*/\1/p' "$stage/enabled.proof")
test -n "$parent"
grep -Fq "inference(gaussian_variable_elimination, [status(thm)], [$parent, theory(arithmetic)])" "$stage/enabled.proof"

sed '/inference(constrained_superposition,/s/0 != f(c)/1 != f(c)/' "$stage/enabled.proof" > "$stage/wrong.proof"
check wrong Unknown 'rule=constrained_superposition verdict=UNKNOWN'
sed '/inference(constrained_superposition,/s/\$less(X0,0)/$less(X0,1)/' "$stage/enabled.proof" > "$stage/guard.proof"
check guard Unknown 'rule=constrained_superposition verdict=UNKNOWN'
sed '/inference(gaussian_variable_elimination,/s/\$sum(f(c),-1)/$sum(f(c),-2)/g' "$stage/enabled.proof" > "$stage/gve.proof"
check gve Unknown 'rule=gaussian_variable_elimination verdict=UNKNOWN'
sed '/^tff(bound,/s/0 = f(c)/1 = f(c)/' "$fixture/input" > "$stage/input"
check enabled Unknown 'rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(bound,/s/\$uminus(1)/$uminus(2)/' "$fixture/input" > "$stage/input"
check enabled Unknown 'rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(goal,/s/\$uminus(1)/$uminus(2)/' "$fixture/input" > "$stage/input"
check enabled Unknown 'rule=file verdict=UNKNOWN'
cp "$fixture/input" "$stage/input"
run split ,uwa_sup=1,avatar=1
grep -q '^% SZS status Theorem ' "$stage/split.out"
sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/split.out" > "$stage/split.proof"
check split VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
test "$(grep -c 'rule=constrained_superposition verdict=VALID' "$stage/split.check")" -eq 2
test "$(grep -c 'rule=avatar_split_clause verdict=VALID' "$stage/split.check")" -eq 3
test "$(grep -c 'rule=avatar_contradiction_clause verdict=VALID' "$stage/split.check")" -eq 4

# Force the power equation to come from a branch, as in SWW662_2.
sed '/^tff(value,/s/power(2,f(c)) = c/(power(2,f(c)) = c | $product(2,power(2,$sum(f(c),$uminus(1)))) = c)/' \
  "$fixture/input" > "$stage/input"
run assumed ,uwa_sup=1,avatar=1
grep -q '^% SZS status Theorem ' "$stage/assumed.out"
sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/assumed.out" > "$stage/assumed.proof"
check assumed VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
test "$(grep -c 'rule=constrained_superposition verdict=VALID' "$stage/assumed.check")" -eq 2
test "$(grep -c 'rule=avatar_split_clause verdict=VALID' "$stage/assumed.check")" -eq 4
test "$(grep -c '~ (spl0).*inference(constrained_superposition,' "$stage/assumed.proof")" -eq 2
reject_branch() {
  sed "$2" "$stage/assumed.proof" > "$stage/$1.proof"
  check "$1" Unknown "rule=$3 verdict=UNKNOWN"
}
reject_branch lost '/0 != f(c).*inference(constrained_superposition,/s/ | ~ (spl0)//' constrained_superposition
reject_branch replaced '/\$sum.*inference(constrained_superposition,/s/spl0/spl1/' constrained_superposition
reject_branch inverted '/inference(constrained_superposition,/s/~ (spl0)/spl0/' constrained_superposition
reject_branch duplicate '/inference(constrained_superposition,/s/~ (spl0)/~ (spl0) | ~ (spl0)/' constrained_superposition
reject_branch elimination '/inference(gaussian_variable_elimination,/s/spl0/spl1/' gaussian_variable_elimination
reject_branch unconditional '/inference(avatar_split_clause,/s/~ (spl0) | //' avatar_split_clause
reject_branch switch '/inference(avatar_split_clause,/s/~ (spl0)/~ (spl2)/' avatar_split_clause
reject_branch cut '/inference(avatar_sat_refutation,/s/ssp0, //' avatar_sat_refutation
cp "$fixture/input" "$stage/input"
for bad in -1 2 on; do
  THVM_TPTP_LANE="$cfg,uwa_sup=$bad" timeout 9 "$solver" --wall=5 "$stage/input" > "$stage/bad.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/bad.out"
done
echo 'inproc constrained superposition: ok'
