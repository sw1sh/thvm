#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=50 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:1,updr_off=1,fsr=1,bsr=0,bs_off=1,lrs=0,discount=1,tfa_fsine=1/1/0/0
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.$2.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.$2.check"
}

cat > "$stage/input" <<'INPUT'
tff(pt,type,p:$int>$o).
tff(qt,type,q:$int>$o).
tff(ft,type,f:$int>$int).
tff(bar,axiom, ! [X:$int] : ~p(X)).
tff(hit,axiom,p(f(f(0)))).
tff(goal,conjecture,q(0)).
INPUT
run off ''
run zero ,gtg=4,gtgl=0
cmp "$stage/off.search" "$stage/zero.search"
grep -q '^% SZS status Timeout ' "$stage/off.out"
run rare ,gtg=4
check rare VerifiedGood
grep -Fq 'rule=resolution verdict=VALID' "$stage/rare.VerifiedGood.check"
run both ,gtg=3
cmp "$stage/rare.proof" "$stage/both.proof"
run top ,gtg=2
grep -q '^% SZS status Timeout ' "$stage/top.out"
cp "$stage/input" "$stage/original"
sed 's/p(f(f(0)))/p(f(0))/' "$stage/original" > "$stage/input"
check rare Unknown

# Repetition within one formula counts once. Two distinct formulas
# need limit two, even though r occurs only once.
cat "$stage/original" > "$stage/input"
cat >> "$stage/input" <<'INPUT'
tff(rt,type,r:$int>$o).
tff(other,axiom,r(f(1))).
INPUT
run one ,gtg=4,gtgl=1
grep -q '^% SZS status Timeout ' "$stage/one.out"
run two ,gtg=4,gtgl=2
check two VerifiedGood

# A top-level existential or negated universal seeds the same
# contradiction, even without any user function symbol.
sed 's/p(f(f(0)))/? [Y:$int] : p(Y)/' "$stage/original" > "$stage/input"
run sym ,gtg=4
grep -q '^% SZS status Timeout ' "$stage/sym.out"
run exists ,gtg=3,gtgl=0
check exists VerifiedGood
sed 's/p(f(f(0)))/~ ( ! [Y:$int] : ~p(Y) )/' "$stage/original" > "$stage/input"
run negative ,gtg=2
check negative VerifiedGood

# A hypothesis is normally a seed but becomes a candidate under gtg.
sed 's/hit,axiom/hit,hypothesis/' "$stage/original" > "$stage/input"
run assumed ''
grep -q '^% SZS status Theorem ' "$stage/assumed.out"
run position ,gtg=5
grep -q '^% SZS status Timeout ' "$stage/position.out"

# Read as Vampire reads it, a problem has its theory axioms added after the
# guess. Addition is rare here though a dozen of them use it.
cat > "$stage/input" <<'INPUT'
tff(pt,type,p:$int>$o).
tff(qt,type,q:$int>$o).
tff(sum,axiom, ! [X:$int] : p($sum(X,X))).
tff(use,axiom, ! [X:$int] : (p(X) => q(X))).
tff(goal,conjecture,q(0)).
INPUT
for mode in 0 1; do
  THVM_TPTP_LANE="cfg:select=0,sup=1,discount=1,vorder=2,awr=1:1,gtg=$mode" \
    timeout 9 "$solver" --wall=3 "$stage/input" > "$stage/sum.out" 2> "$stage/sum.trace" || true
  grep -Eq "^\[TG\] active: .*p\(int_sum\(X[0-9]+,X[0-9]+\)\).*goal:$mode" "$stage/sum.trace"
done
