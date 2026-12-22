#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=60 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=0,awr=1:1,updr_off=1,der=0,fsr=1,bsr=0,bs_off=1,lrs=0,discount=1
select=',tfa_fsine=1/2/0/0'

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 8 "$solver" --proof --wall=3 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" >"$stage/$1.proof"
}

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.check"
}

cat >"$stage/input" <<'INPUT'
tff(value_type,type,value:$tType).
tff(other_type,type,other:$tType).
tff(a_type,type,a:value).
tff(p_type,type,p:value>$o).
tff(q_type,type,q:value>$o).
tff(f_type,type,f:other>other).
tff(unrelated,axiom, ! [X:other] : f(X)=X).
tff(link,axiom, ! [X:value] : (p(X) => q(X))).
tff(seed,axiom,p(a)).
tff(goal,conjecture,q(a)).
INPUT

run enabled "$select"
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'tfa_fsine=1/2/0/0 pruned=1 integer_only=0' "$stage/enabled.trace"
check enabled VerifiedGood
grep -Fq 'inference(resolution, [status(thm)], [c0, c2])' "$stage/enabled.proof"
sed 's/\[c0, c2\]/[c2, c0]/' "$stage/enabled.proof" >"$stage/reverse.proof"
check reverse VerifiedGood
sed 's/\[c0, c2\]/[c0, c0]/' "$stage/enabled.proof" >"$stage/pivot.proof"
check pivot 'Unknown|VerifiedBad'
sed '/\[c0, c2\]/s/p(a)/q(a)/' "$stage/enabled.proof" >"$stage/result.proof"
check result 'Unknown|VerifiedBad'
sed '/\[c0, c2\]/s/inference(resolution,/inference(unsupported,/' "$stage/enabled.proof" >"$stage/rule.proof"
check rule 'Unknown|VerifiedBad'

run ordinary ''
run off ',tfa_fsine=0'
grep -q '^% SZS status Theorem ' "$stage/ordinary.out"
cmp "$stage/ordinary.proof" "$stage/off.proof"
check ordinary VerifiedGood

run arithmetic_only ',tfa_simple=1'
grep -q '^% SZS status Error ' "$stage/arithmetic_only.out"

sed '/^tff(seed,/s/p(a)/~p(a)/' "$stage/input" >"$stage/altered"
mv "$stage/altered" "$stage/input"
check enabled 'Unknown|VerifiedBad'

cat >"$stage/input" <<'INPUT'
tff(value_type,type,value:$tType).
tff(other_type,type,other:$tType).
tff(a_type,type,a:value).
tff(b_type,type,b:other).
tff(q_type,type,q:value>$o).
tff(noise_type,type,noise:other>$o).
tff(left,axiom,noise(b)).
tff(right,axiom,~noise(b)).
tff(goal,conjecture,q(a)).
INPUT
run partial "$select"
grep -Fq 'tfa_fsine=1/2/0/0 pruned=1 integer_only=0' "$stage/partial.trace"
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$stage/partial.out"

echo 'inproc pre-erasure TF0 premise selection: ok'
