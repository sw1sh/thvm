#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/smt-chain.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=5 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0,der=0,updr_off=1,fsr=0,bs_off=1
run() {
  THVM_TPTP_LANE="$cfg,smt_fun=$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}
reject() {
  local proof=$stage/${4:-enabled}.proof
  sed -e "/^cnf($2,/!b" -e "$3" "$proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}

cp "$fixture" "$stage/input"
run prior 5
grep -q '^% SZS status Timeout ' "$stage/prior.out"
run enabled 7
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model congruence chain: step=0 .*apps=.*apps=.*apps=.*alias=.*distinct=' "$stage/enabled.search"
check enabled VerifiedGood
grep -Fq 'erased TFF verified: 84 records' "$stage/enabled.check"
grep -Fq 'final conflict checked: 11 clauses over 10 names' "$stage/enabled.check"
test "$(grep -c 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/enabled.check")" = 4

reject value p44 's/y != int_0/y != i/'
reject sign p44 's/y != x/y = x/'
reject output p47 's/unpack(q)/unpack(p)/'
reject read p51 's/get(a,v)/get(a,u)/'
reject key p55 's/pack(i)/pack(int_0)/'
reject bound p59 's/int_less(i,int_0)/int_less(int_0,i)/'
reject result p59 's/int_0 = i/int_0 != i/'
reject theory p55 's/theory(equality)/theory(arithmetic)/'
reject link p50 's/p46/p45/'
reject guard p62 's/ | ~spl4//'
for i in 0 2 4 6 8 10 12 14 16 18; do
  reject "missing$i" sat_ref "s/ssp$i, //"
done
reject conclusion sat_ref 's/, sct11//'

sed -e '/^tff(alias,/d' -e 's/x!=0/x!=y/' "$fixture" > "$stage/input"
run direct 7
grep -q '^% SZS status Theorem ' "$stage/direct.out"
grep -q 'model congruence chain: step=0 ' "$stage/direct.search"
check direct VerifiedGood
test "$(grep -c 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/direct.check")" = 3

# Each proper subset admits a model. No other reasoning should close it.
for name in lower upper left_key right_key left_read right_read left_value right_value alias distinct; do
  sed "/^tff($name,/d" "$fixture" > "$stage/input"
  run "without_$name" 7
  if grep -Eq '^% SZS status (Theorem|Unsatisfiable) ' "$stage/without_$name.out" ||
     grep -q 'model congruence chain:' "$stage/without_$name.search"; then
    exit 1
  fi
done
sed 's/get(a,u)=p/get(a,v)=p/' "$fixture" > "$stage/input"
cp "$stage/enabled.proof" "$stage/original.proof"
check original Unknown
# Replace the explicit disequality by a successor and an upper bound.
sed -e '/^tff(lower,/i\
tff(z_type,type,z:$int).
' -e 's/alias,axiom,y=0/alias,axiom,x=$sum(z,1)/;s/distinct,axiom,x!=0/distinct,axiom,~$less(z,y)/' \
  "$fixture" > "$stage/input"
run prior_successor 7
grep -q '^% SZS status Timeout ' "$stage/prior_successor.out"
run successor 8
grep -q '^% SZS status Theorem ' "$stage/successor.out"
grep -q 'model congruence chain: step=0 .*apps=.*apps=.*apps=.*successor=' "$stage/successor.search"
check successor VerifiedGood
grep -Fq 'erased TFF verified: 84 records' "$stage/successor.check"
grep -Fq 'step=p44 rule=arithmetic_tautology verdict=VALID' "$stage/successor.check"
test "$(grep -c 'rule=theory_tautology_sat_conflict verdict=VALID' "$stage/successor.check")" = 3
reject offset p44 's/int_1/int_0/' successor
reject direction p44 's/int_less(z,y)/int_less(y,z)/' successor
reject polarity p44 's/y != x/y = x/' successor
echo 'Named reads, integer bounds, successor and AVATAR citations passed'
