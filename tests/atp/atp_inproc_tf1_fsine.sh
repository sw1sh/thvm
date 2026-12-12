#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1
export THVM_ATP_FOF_SAT=100 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=0,awr=1:1,updr_off=1,der=0,fsr=1,bsr=0,bs_off=1,lrs=0,discount=1
select=',tfa_fsine=1/1/0/0'

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 8 "$solver" --proof --wall=3 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" >"$stage/$1.search" || true
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" >"$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.check"
}
error() {
  THVM_TPTP_LANE="$cfg$1" timeout 8 "$solver" --wall=3 "$stage/input" >"$stage/error.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error.out"
}

cat >"$stage/types" <<'INPUT'
tff(ty,type,s:$tType).
tff(ty2,type,t:$tType).
tff(x_t,type,x:s).
tff(z_t,type,z:s).
tff(y_t,type,y:t).
tff(p_t,type,p: !>[A:$tType] : (A > $o)).
tff(q_t,type,q: !>[A:$tType] : (A > $o)).
INPUT
cat "$stage/types" - >"$stage/input" <<'INPUT'
tff(noise,axiom,q(t,y)).
tff(seed,axiom,p(s,x)).
tff(goal,conjecture,p(s,x)).
INPUT
run enabled "$select"
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'tfa_fsine=1/1/0/0 pruned=1 integer_only=0' "$stage/enabled.trace"
check enabled VerifiedGood
run ordinary ''
run off ',tfa_fsine=0'
cmp "$stage/ordinary.proof" "$stage/off.proof"
cmp "$stage/ordinary.search" "$stage/off.search"
grep -Fq 'q(t_,y)' "$stage/ordinary.search"
if grep -Fq 'q(t_,y)' "$stage/enabled.search"; then
  exit 1
fi
error "$select,tfa_simple=1"
error "$select,fsine=1/1/0/0"
cp "$stage/input" "$stage/original"
sed '/^tff(seed,/s/p(s,x)/p(s,z)/' "$stage/original" >"$stage/input"
check enabled 'Unknown|VerifiedBad'
sed '/^tff(noise,/s/q(t,y)/q(t,x)/' "$stage/original" >"$stage/input"
error "$select"

# A bare numeral introduces arithmetic even without a $int declaration.
cat "$stage/types" - > "$stage/input" <<'INPUT'
tff(noise,axiom,2 = 2).
tff(seed,axiom,p(s,x)).
tff(goal,conjecture,p(s,x)).
INPUT
error "$select"
# The surviving problem is consistent. It cannot certify the full input.
cat "$stage/types" - >"$stage/input" <<'INPUT'
tff(left,axiom,q(t,y)).
tff(right,axiom,~q(t,y)).
tff(goal,conjecture,p(s,x)).
INPUT
run partial "$select"
grep -Fq 'tfa_fsine=1/1/0/0 pruned=1' "$stage/partial.trace"
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$stage/partial.out"

# At depth one the goal must retain both nested branch definitions.
cat "$stage/types" - >"$stage/input" <<'INPUT'
tff(noise,axiom,q(t,y)).
tff(seed,axiom,p(s,x)).
tff(branch,axiom,q(s,z)).
tff(goal,conjecture,$ite(p(s,x),$let(tmp:s,tmp:=z,$ite(q(s,tmp),x,z)),z)=x).
INPUT
run nested "$select"
grep -q '^% SZS status Theorem ' "$stage/nested.out"
grep -Fq 'tfa_fsine=1/1/0/0 pruned=1' "$stage/nested.trace"
grep -Fq 'tx_value0' "$stage/nested.search"
grep -Fq 'tx_value1' "$stage/nested.search"
echo 'inproc pre-erasure TF1 and TX1 premise selection passed'
