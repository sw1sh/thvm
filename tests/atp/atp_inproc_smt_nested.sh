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
fixture=$root/tests/atp/data/tfa/smt-nested.p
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
grep -q 'erased TFF verified: 36 records' "$stage/nested.check"
grep -q 'final conflict checked: 4 clauses over 3 names' "$stage/nested.check"
for id in p24 p25 p26 p27 p31 sat_ref; do
  grep -Eq "erased TFF step=$id rule=.*verdict=VALID" "$stage/nested.check"
done

reject() {
  local name=$1 id=$2 edit=$3
  sed -e "/^cnf($id,/!b" -e "$edit" "$stage/nested.proof" > "$stage/$name.proof"
  if cmp -s "$stage/nested.proof" "$stage/$name.proof"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [[ "$name" != attribution ]]; then
    grep -Eq "step=$id rule=.*verdict=UNKNOWN" "$stage/$name.check"
  fi
}
reject leaf p24 's/t2tb(k)/t2tb(j)/'
reject nested_index p24 's/t2tb(i)/t2tb(j)/'
reject endpoint p24 's/i != k/i != j/'
reject equality p24 's/i != k/i = k/'
reject attribution p24 's/theory(equality)/theory(arithmetic)/'
reject component p25 's/p24, p2/p24, p10/'
reject assumption p26 's/ | ~spl2//'
reject successor p27 's/int_1/int_0/'
reject lower p27 's/int_less(k,i)/int_less(i,k)/'
reject wrong_sort p27 's/int_less(k,/int_less(a,/g;s/i = k/i = a/'
reject pivot p31 's/p30, p26/p30, p25/'
reject missing sat_ref 's/ssp2, //'
reject conflict sat_ref 's/, sct6//'

# For j = i + 2, k = i + 1 gives a model with distinct reads.
sed 's/sum(i,1)/sum(i,2)/' "$fixture" > "$stage/input"
cp "$stage/nested.proof" "$stage/changed.proof"
check changed Unknown
run wide 5
grep -q '^% SZS status Timeout ' "$stage/wide.out"
# Two different arrays need not agree even when i = k.
sed -e '/^tff(a_type/a\
tff(b_type,type,b:array).
' -e '/^tff(at_k/s/get(a,/get(b,/' "$fixture" > "$stage/input"
run arrays 5
grep -q '^% SZS status Timeout ' "$stage/arrays.out"
sed -e 's/tb2t2(get(a,t2tb(i)))=white/white=tb2t2(get(a,t2tb(i)))/' \
    -e 's/white!=tb2t2(get(a,t2tb(k)))/tb2t2(get(a,t2tb(k)))!=white/' "$fixture" > "$stage/input"
run reversed 5
check reversed VerifiedGood
cp "$fixture" "$stage/input"
echo 'Nested function conflict and strict replay passed'
