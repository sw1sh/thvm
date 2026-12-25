#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
fixture="$root/tests/atp/data/tfa/norm-ineq-eval.p"
cp "$fixture" "$stage/input"
cfg=cfg:select=27,avatar=0,sup=1,smt=1,tha=1,discount=1,fsr=0,bs_off=1,unfold_defs=0,awr=1:1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.check"
}

solve() {
  THVM_TPTP_LANE="$cfg,norm_ineq=$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.p"
  grep -F 'inference(evaluation,' "$stage/$1.p" | grep -F '$less(0,$uminus(X0))' | grep -Fq '$sum($sum(X0,1),-300)'
  check "$1" VerifiedGood
  test "$(grep -c 'rule=evaluation verdict=VALID' "$stage/$1.check")" = 2
}

reject() {
  sed "$2" "$stage/folded.p" > "$stage/$1.p"
  if cmp -s "$stage/folded.p" "$stage/$1.p"; then
    exit 1
  fi
  check "$1" Unknown
  grep -Fq "rule=${3:-evaluation} verdict=UNKNOWN" "$stage/$1.check"
}

solve ordinary 1
grep -Fq '[inequality_normalization 0]' "$stage/ordinary.trace"
solve folded 2
grep -F 'active:' "$stage/folded.trace" | grep -F 'int_less(int_0,int_neg(X0))' | grep -Fq '[evaluation 1]'
grep -F 'inference(evaluation,' "$stage/folded.p" | grep -Fq '[p1, theory(arithmetic)]'

reject sign '/inference(evaluation,/s/\$uminus(X0)/X0/'
reject constant '/inference(evaluation,/s/,-300)/,-299)/'
reject predicate '/inference(evaluation,/s/p0(X0)/p2(X0)/'
reject theory '/inference(evaluation,/s/theory(arithmetic)/theory(equality)/'
reject wrong_zero '/inference(inequality_normalization,/s/\$sum(0,/\$sum(1,/' inequality_normalization
sed 's/\$less(X,300)/$less(X,299)/' "$fixture" > "$stage/input"
check folded Unknown
grep -Fq 'rule=file verdict=UNKNOWN' "$stage/folded.check"
# At X=300 the second comparison is true. Keep every earlier step consistent.
sed 's/p3(1)/p3(300)/' "$fixture" > "$stage/input"
sed -E 's/(p[0-3])\(1\)/\1(300)/g;s/\$uminus\(1\)/$uminus(300)/g;s/\$sum\(1,1\)/$sum(300,1)/g' \
  "$stage/folded.p" > "$stage/endpoint.p"
check endpoint Unknown
grep -Fq 'rule=evaluation verdict=UNKNOWN' "$stage/endpoint.check"
grep -Fq 'rule=evaluation verdict=VALID' "$stage/endpoint.check"
echo 'Normalized integer evaluation and strict controls passed'
