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
fixture=$root/tests/atp/data/tfa/smt-table.p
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
run previous 5
grep -q '^% SZS status Timeout ' "$stage/previous.out"
run table 6
grep -q '^% SZS status Theorem ' "$stage/table.out"
grep -q 'model arithmetic conflict:' "$stage/table.search"
check table VerifiedGood
grep -q 'erased TFF verified: 66 records' "$stage/table.check"
grep -q 'final conflict checked: 8 clauses over 7 names' "$stage/table.check"
test "$(grep -c 'rule=arithmetic_tautology verdict=VALID' "$stage/table.check")" = 3

reject() {
  local name=$1 id=$2 edit=$3
  sed -e "/^[a-z]*($id,/!b" -e "$edit" "$stage/table.proof" > "$stage/$name.proof"
  if cmp -s "$stage/table.proof" "$stage/$name.proof"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [ -n "${4:-}" ]; then
    grep -Eq "step=$id rule=.*verdict=UNKNOWN" "$stage/$name.check"
  fi
}
reject lower p66 's/sk0,int_0/sk0,int_1/' direct
reject upper p66 's/sk0,int_3/sk0,int_4/' direct
reject sign p73 's/~int_less(get/int_less(get/' direct
reject size p66 's/)),int_3/)),int_2/' direct
reject wrong_index p73 's/idx(sk0)/idx(sk1)/' direct
reject repeated p66 's/idx(int_2)/idx(int_1)/' direct
reject missing p73 's/ | int_0 != get(idx(int_1))//' direct
reject nonnumeric p66 's/!= int_2/!= sk1/' direct
reject out_of_range p73 's/!= int_2/!= int_3/' direct
reject duplicate p80 's/!= int_2/!= int_1/' direct
reject same p80 's/sk0 = sk1/sk0 = sk0/' direct
reject different p80 's/!= get(idx(sk1))/!= get(idx(sk0))/' direct
reject guard p80 's/sk1,int_3/sk1,int_2/' direct
reject argument p80 's/idx(int_2)/idx(sk1)/' direct
reject witness f3_sk 's/sk0/sk1/'
reject attribution p80 's/theory(arithmetic)/theory(equality)/'
reject citation p67 's/p66, c3/p66, c4/'
for id in 17 18 19; do
  reject "missing_$id" sat_ref "s/, sct$id//" direct
done
# Missing, out-of-range and colliding entries admit counterexamples.
for variant in partial outside collision; do
  case "$variant" in
    partial) sed '/^tff(second,/d' "$fixture" ;;
    outside) sed 's/idx(0))=2/idx(0))=3/' "$fixture" ;;
    collision) sed 's/idx(0))=2/idx(0))=1/' "$fixture" ;;
  esac > "$stage/input"
  cp "$stage/table.proof" "$stage/$variant.proof"
  check "$variant" Unknown
  run "live_$variant" 6
  grep -q '^% SZS status Timeout ' "$stage/live_$variant.out"
done
for size in 2 16 17; do
  awk -v n="$size" '
    /^tff\(first,/ {
      for (i=0;i<n;i++) printf "tff(cell%d,axiom,get(idx(%d))=%d).\n",i,i,n-i-1
    }
    /^tff\((first|second|third),/ { next }
    { gsub(/,3\)/,","n")"); print }
  ' "$fixture" > "$stage/input"
  run "size$size" 6
  if [ "$size" = 17 ]; then
    grep -q '^% SZS status Timeout ' "$stage/size17.out"
    if grep -q 'model arithmetic conflict:' "$stage/size17.search"; then
      exit 1
    fi
  else
    check "size$size" VerifiedGood
  fi
done
cp "$fixture" "$stage/input"
echo 'Finite table range and injectivity replay passed'
