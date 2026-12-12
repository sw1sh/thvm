#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0
fixture=$root/tests/atp/data/tfa/smt-nested-witness.p
run() {
  THVM_TPTP_LANE="$cfg,smt_fun=$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

cp "$fixture" "$stage/input"
run ordinary 0
run previous 4
cmp "$stage/ordinary.search" "$stage/previous.search"
grep -q '^% SZS status Timeout ' "$stage/previous.out"
run nested 5
grep -q '^% SZS status Theorem ' "$stage/nested.out"
grep -q 'model arithmetic conflict:' "$stage/nested.search"
grep -Fq 'theory(equality)' "$stage/nested.proof"
check nested VerifiedGood
grep -q 'erased TFF verified: 40 records' "$stage/nested.check"
grep -q 'final conflict checked: 5 clauses over 4 names' "$stage/nested.check"
for id in f3_sk p34 p27 p23 p31 p33 p38 sat_ref; do
  grep -Eq "erased TFF step=$id rule=.*verdict=VALID" "$stage/nested.check"
done

reject() {
  local name=$1 id=$2 edit=$3
  sed -e "/^[a-z]*($id,/!b" -e "$edit" "$stage/nested.proof" > "$stage/$name.proof"
  if cmp -s "$stage/nested.proof" "$stage/$name.proof"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}
reject scope f3_sk 's/sk0(A)/sk0(a)/g'
reject fresh f3_sk 's/\[sk0\]/[a]/'
reject stale f3_sk 's/sk0(A)/t2tb(A)/g'
reject arity p34 's/sk0(a)/sk0(a,a)/g'
reject constant p34 's/sk0(a)/sk0/g'
reject array p34 's/sk0(a)/a/g'
reject untyped p34 's/sk0(a)/t2tb(i)/g'
reject offset p34 's/int_1/int_0/'
reject endpoint p34 's/i = sk0(a)/i = j/'
reject substitution p27 's/sk0(a)/sk0(i)/'
reject component p23 's/p2\]/p27]/'
reject erased_guard p38 's/ | ~spl0//'
reject missing sat_ref 's/ssp0, //'
sed 's/\[K:\$int\]/[K:array]/' "$fixture" > "$stage/input"
cp "$stage/nested.proof" "$stage/sort.proof"
check sort Unknown
sed 's/sum(i,1)/sum(i,2)/' "$fixture" > "$stage/input"
cp "$stage/nested.proof" "$stage/changed.proof"
check changed Unknown
run wide 5
grep -q '^% SZS status Timeout ' "$stage/wide.out"
cp "$fixture" "$stage/input"
echo 'Quantified nested index and strict replay passed'

fixture=$root/tests/atp/data/tfa/smt-nested-successor.p
cp "$fixture" "$stage/input"
run successor_off 4
grep -q '^% SZS status Timeout ' "$stage/successor_off.out"
run successor 5
grep -q '^% SZS status Theorem ' "$stage/successor.out"
grep -q 'model arithmetic conflict:' "$stage/successor.search"
check successor VerifiedGood
grep -q 'erased TFF verified: 40 records' "$stage/successor.check"
grep -q 'step=f2_sk rule=skolemisation verdict=VALID' "$stage/successor.check"
grep -q 'step=p34 rule=arithmetic_tautology verdict=VALID' "$stage/successor.check"
sed '/^fof(f2_sk,/s/int_1/int_0/' "$stage/successor.proof" > "$stage/upper_witness.proof"
check upper_witness Unknown
grep -q 'Skolem tuple refused: f2_sk' "$stage/upper_witness.check"
sed '/^cnf(p34,/s/sk1 != int_sum/i != int_sum/' "$stage/successor.proof" > "$stage/upper_bound.proof"
check upper_bound Unknown
grep -q 'step=p34 rule=arithmetic_tautology verdict=UNKNOWN' "$stage/upper_bound.check"
sed 's/T=\$sum(i,1)/$sum(i,1)=T/' "$fixture" > "$stage/input"
run flipped 5
check flipped VerifiedGood
sed 's/sum(i,1)/sum(i,2)/' "$fixture" > "$stage/input"
cp "$stage/successor.proof" "$stage/changed_upper.proof"
check changed_upper Unknown
run wide_upper 5
grep -q '^% SZS status Timeout ' "$stage/wide_upper.out"
cp "$fixture" "$stage/input"
echo 'Fresh successor endpoint and strict replay passed'
