#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-power/input
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1,uwa_sup=1,uwa_unit=1,smt_pred=1,bound_res=1
select=',tfa_fsine=1/2/0/0'

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" >"$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" >"$stage/$1.proof"
}
error() {
  THVM_TPTP_LANE="$cfg$1" timeout 9 "$solver" --wall=4 "$stage/input" >"$stage/error.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error.out"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

# Keep a second sort live through type checking. Only the selected problem
# can use the integer-only search rules.
cat >"$stage/noise" <<'INPUT'
tff(junk_sort,type,junk:$tType).
tff(noise_type,type,noise:junk>$o).
tff(unrelated,axiom, ! [X:junk] : noise(X)).
INPUT
cat "$stage/noise" "$fixture" >"$stage/input"
run ordinary ''
run off ,tfa_fsine=0
cmp "$stage/ordinary.search" "$stage/off.search"
cmp "$stage/ordinary.proof" "$stage/off.proof"
grep -Fq 'noise(' "$stage/ordinary.search"
run shallow ,tfa_fsine=1/1/0/0
grep -q '^% SZS status Timeout ' "$stage/shallow.out"
if grep -Fq 'power1(X0,int_0) = int_1' "$stage/shallow.search"; then
  exit 1
fi
run mixed "$select"
grep -q '^% SZS status Theorem ' "$stage/mixed.out"
check mixed VerifiedGood
grep -Fq 'problem_formulas=6 problem_declarations=5 problem_unread=0' "$stage/mixed.check"
grep -Fq 'tfa_fsine=1/2/0/0 pruned=1 integer_only=1' "$stage/mixed.trace"
grep -Fq 'power1(X0,int_0) = int_1' "$stage/mixed.search"
test "$(grep -c 'inference(constrained_superposition,' "$stage/mixed.proof")" -eq 2
if grep -Fq 'noise(' "$stage/mixed.search"; then
  exit 1
fi
for bad in 1/2/0/1 1/2/0 1/-1/0/0 1/2/0/0x 0/2/0/0 nan/2/0/0 1/4294967296/0/0; do
  error ",tfa_fsine=$bad"
done
error "$select,fsine=1/1/0/0"
error ",fsine=1/1/0/0$select"
sed 's/noise(X)/noise(1)/' "$stage/noise" >"$stage/input"
cat "$fixture" >>"$stage/input"
error "$select"

# Replay with the unused integer axiom still present in the original.
sed -e '1d' -e 's/junk/$int/g' "$stage/noise" >"$stage/input"
cat "$fixture" >>"$stage/input"
run integer "$select"
check integer VerifiedGood
grep -Fq 'rule=avatar_sat_refutation verdict=VALID' "$stage/integer.check"
sed '/^tff(definition,/s/power1(2,/power1(3,/' "$stage/input" >"$stage/altered"
mv "$stage/altered" "$stage/input"
cp "$stage/integer.proof" "$stage/altered.proof"
check altered Unknown

# The retained subset is satisfiable. The full input is inconsistent.
cat >"$stage/input" <<'INPUT'
tff(p_type,type,p:$int>$o).
tff(q_type,type,q:$int>$o).
tff(left,axiom,p(0)).
tff(right,axiom,~p(0)).
tff(goal,conjecture,q(1)).
INPUT
run partial "$select"
grep -Fq 'tfa_fsine=1/2/0/0 pruned=1' "$stage/partial.trace"
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$stage/partial.out"

if [[ -n ${3:-} ]]; then
  cp "$3" "$stage/input"
  export THVM_ATP_FOF_SAT=128
  run sww "$select"
  grep -q '^% SZS status Theorem ' "$stage/sww.out"
  check sww VerifiedGood
  grep -Fq 'problem_formulas=67 problem_declarations=41 problem_unread=0' "$stage/sww.check"
  grep -Fq 'rule=superposition verdict=VALID' "$stage/sww.check"
  grep -Fq 'rule=avatar_sat_refutation verdict=VALID' "$stage/sww.check"
  sed '/^tff(power_1,/{n;s/power1(X,1)/power1(X,2)/;}' "$3" >"$stage/input"
  cp "$stage/sww.proof" "$stage/sww_changed.proof"
  check sww_changed Unknown
fi
echo 'inproc pre-erasure TFA premise selection: ok'
