#!/usr/bin/env bash
# NUM860_1 exercises a drop and reselection of the same component on adjacent steps.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$here/data/tfa/native_replay/num860/input" "$stage/input"
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500
unset THVM_FOL_VAVATAR
cfg=$(cat <<'LANE'
cfg:select=14,avatar=1,sac=0,lrs=0,sp=1,spb=0,s2a=0,s2a_formula=1,s2agt=32,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=0,bsr=0,urr=3,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=1,bs_off=0,thi=4,smt=1,tha=1,awr=3:1,ev=1,vavatar=1,acc=0
LANE
)

check() {
  local name=$1 status=$2 step=$3
  timeout 14 "$checker" --check --szs "$stage/$name.proof" > "$stage/$name.check" 2>&1
  grep -q "^% SZS status $status " "$stage/$name.check"
  grep -Fq "typed step=$step" "$stage/$name.check"
}

solve() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 12 "$solver" --proof --wall=7 "$stage/input" \
    > "$stage/$name.out" 2> "$stage/$name.trace"
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" > "$stage/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/$name.out" > "$stage/$name.proof"
  THVM_PROOFCHECK_STEPS=1 timeout 14 "$checker" --check --szs "$stage/$name.proof" > "$stage/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$stage/$name.check"
}

solve ordinary ''
solve off ',add=0'
solve on ',add=1'
THVM_FOL_VAVATAR=1:add=on solve env ''
for ext in search proof; do
  cmp "$stage/ordinary.$ext" "$stage/off.$ext"
  cmp "$stage/on.$ext" "$stage/env.$ext"
done
if grep -Eq 'delete-deactivated|restore-component' "$stage/ordinary.search"; then
  echo 'ordinary mode changed the active branch store' >&2
  exit 1
fi
grep -Fq 'delete-deactivated: id:40 guard:0 component:0 step:33' "$stage/on.search"
grep -Fq 'delete-deactivated: id:42 guard:0 component:0 step:33' "$stage/on.search"
grep -Fq 'restore-component: id:119 old:24 guard:0 step:34' "$stage/on.search"
grep -Fq '[split 20] {id:119,step:34,' "$stage/on.search"
grep -Fq 'restore-component: id:122 old:80 guard:18 step:34' "$stage/on.search"

# A saved proof of this search holds the steps the edits below need.
cp "$here/data/tfa/native_replay/num860/restored" "$stage/saved.proof"
check saved VerifiedGood 'p123 rule=avatar_component_clause verdict=VALID'
check saved VerifiedGood 'sat_ref rule=avatar_sat_refutation verdict=VALID'
reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/saved.proof" > "$stage/$name.proof"
  if cmp -s "$stage/saved.proof" "$stage/$name.proof"; then
    echo "$name did not change the proof" >&2
    exit 1
  fi
  check "$name" Unknown "$step rule=$rule verdict=UNKNOWN"
}
reject wrong_guard p123 avatar_component_clause 's/sdef18/sdef0/'
reject restored_sign p123 avatar_component_clause 's/~ (spl18)/spl18/'
reject wrong_endpoint p3757 arithmetic_tautology 's/max(sk4,sk3) != sk4/max(sk4,sk3) != sk3/'
reject wrong_equality p3757 arithmetic_tautology 's/ != sk4/ = sk4/'
reject lost_strictness p3757 arithmetic_tautology 's/~ (\$less(sk3,max(sk4,sk3)))/$less(sk3,max(sk4,sk3))/'
reject wrong_left p59 resolution 's/summation(X2)/summation(X0)/'
reject wrong_right p59 resolution 's/max(X0,X1)/max(X1,X0)/'
reject wrong_parent p59 resolution 's/c8, c0/c8, c1/'
for bad in -1 2 256 true 1,avatar=0 1,vavatar=0; do
  THVM_TPTP_LANE="$cfg,add=$bad" timeout 10 "$solver" --wall=5 "$stage/input" > "$stage/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$stage/bad.out"
done
echo 'inproc AVATAR deletion and strict component replay passed'
