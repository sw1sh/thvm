#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
fixture=$root/tests/atp/data/tfa/nested-difference.p
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0,der=1,updr_off=1,fsr=0,bs_off=1,cnf=2,nm=0

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q "^% SZS status $3 " "$stage/$1.out"
  if [ "$3" != Error ]; then
    grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
    sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  fi
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
reject() {
  sed "$3" "$stage/$1.proof" > "$stage/$2.proof"
  ! cmp -s "$stage/$1.proof" "$stage/$2.proof" || exit 1
  check "$2" Unknown
}

run ordinary ',vpp.tgt=0' Timeout
run disabled ',vpp.tgt=0,tfa_simple=0' Timeout
cmp "$stage/ordinary.search" "$stage/disabled.search"
grep -Fq 'marked(int_sum(int_product(int_2,a),int_neg(b)))' "$stage/ordinary.search"
run invalid ',tfa_simple=2' Error
run typed ',vpp.tgt=0,tfa_simple=1' Theorem
grep -Fq 'marked(int_sum(a,int_neg(int_sum(b,int_neg(a)))))' "$stage/typed.search"
check typed VerifiedGood
grep -Fq 'step=p16 rule=demodulation verdict=VALID' "$stage/typed.check"
reject typed missing '/^tff(p16,/s/(~ (spl0) | ~ (spl2))/~ (spl2)/'
reject typed duplicate '/^tff(p16,/s/spl2/spl0/'
reject typed flipped '/^tff(p16,/s/~ (spl0)/spl0/'
reject typed wrong_rhs '/^tff(p16,/s/uminus(k)/uminus(a)/'
reject typed parent '/^tff(p16,/s/p2, p6/p6, p6/'
reject typed rule '/^tff(p16,/s/demodulation/unrecognized/'
reject typed absent '/^tff(ssp0,/s/, sdef0//'
reject typed swapped '/^tff(ssp0,/s/sdef0/sdef2/'
reject typed unrelated '/^tff(ssp0,/s/c0,/c1,/'
reject typed unproved '/^tff(sat_ref,/s/ssp0, //'
run erased ',vpp.tgt=1,tfa_simple=1' Theorem
erased erased.proof erased/nested-difference.proof
check erased VerifiedGood
grep -Fq 'erased TFF simple evaluation' "$stage/erased.check"
grep -Fq 'erased TFF verified: 37 records' "$stage/erased.check"
reject erased changed '/^fof(f1,/s/int_neg(a)/int_neg(k)/'
reject erased citation '/^fof(f1,/s/seed/binding/'
reject erased normalized "/^fof(f1,/s/file('input', seed)/inference(theory_normalization, [status(thm)], [file('input', seed)])/"
reject erased conflict '/^cnf(sat_ref,/s/, sct6//'
for mode in typed erased; do
  sed '/^tff(seed,/s/difference(b,a)/difference(b,k)/' "$fixture" > "$stage/input"
  ! cmp -s "$fixture" "$stage/input" || exit 1
  check "$mode" Unknown
  cp "$fixture" "$stage/input"
done
