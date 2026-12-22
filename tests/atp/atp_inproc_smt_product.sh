#!/usr/bin/env bash
# Isolate clausal arithmetic on two conflicts from SWW609_2. A false
# conjecture asks for a refutation through the ordinary saturation lane.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/smt-product
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1

run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$name.out" 2> "$stage/$name.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$name.trace" > "$stage/$name.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/$name.out" > "$stage/$name.proof"
}

check() {
  local name=$1 status=$2 detail=$3
  timeout 14 "$checker" --check --szs "$stage/$name.proof" > "$stage/$name.log" 2>&1
  grep -Fxq "% SZS status $status for $name.proof" "$stage/$name.log"
  grep -Fq "$detail" "$stage/$name.log"
}

reject() {
  local name=$1 edit=$2
  sed -e "/^tff(p$lemma,/!b" -e "$edit" "$stage/$case.proof" > "$stage/$name.proof"
  if cmp -s "$stage/$case.proof" "$stage/$name.proof"; then
    echo "$name did not change the proof" >&2
    exit 1
  fi
  check "$name" Unknown "step=p$lemma rule=arithmetic_tautology verdict=UNKNOWN"
}

for case in sign mean aliases; do
  cp "$fixture/$case.p" "$stage/input"
  run "$case-base" ''
  run "$case-off" ',smt_product=0'
  cmp "$stage/$case-base.search" "$stage/$case-off.search"
  grep -q '^% SZS status Timeout ' "$stage/$case-base.out"
  run "$case" ',smt_product=1'
  grep -q '^% SZS status Theorem ' "$stage/$case.out"
  case $case in
    sign) lemma=4; count=12; core='0 1 2' ;;
    mean) lemma=8; count=18; core='0 1 2 3 4' ;;
    aliases) lemma=10; count=26; core='2 3 4 5 6 1 0' ;;
  esac
  sed 's/(passive)//g' "$stage/$case.search" | grep -Fxq "[TG] model arithmetic conflict: step=0 model=0 lemma=$lemma core $core"
  check "$case" VerifiedGood "step=p$lemma rule=arithmetic_tautology verdict=VALID"
  test "$(grep -c 'typed step=.*verdict=VALID' "$stage/$case.log")" = "$count"
  reject "$case-sign" 's/~ (\$less(0,y))/$less(0,y)/'
  reject "$case-factor" 's/\$product(y,q)/$product(q,q)/'
  reject "$case-theory" 's/theory(arithmetic)/theory(equality)/'
  if [[ $case == sign ]]; then
    reject strict_product 's/~ (\$less(\$product(y,q),0))/$less(0,$product(y,q))/'
  else
    reject "$case-coeff" 's/\$product(2,m)/$product(1,m)/'
    reject "$case-order" 's/\$less(m,y)/$less(y,m)/'
    if [[ $case == aliases ]]; then
      reject alias_square 's/\$product(y,y) != u/$product(y,q) != u/'
      reject alias_sum 's/t != \$sum(q,y)/t != $sum(m,y)/'
      reject alias_polarity 's/ != u/ = u/'
    else
      reject strict_square 's/~ (\$less(x,\$product(y,y)))/$less($product(y,y),x)/'
    fi
  fi
  sed 's/\$less(0,y)/$less(y,0)/' "$fixture/$case.p" > "$stage/input"
  cp "$stage/$case.proof" "$stage/$case-input.proof"
  check "$case-input" Unknown 'rule=file verdict=UNKNOWN'
done
echo 'inproc signed-product conflicts and strict replay passed'
