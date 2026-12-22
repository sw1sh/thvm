#!/usr/bin/env bash
# The predicate goal makes the front end emit an explicit product certificate.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/smt-product
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_LANE=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1

check() {
  local name=$1 status=$2 detail=$3
  timeout 14 "$checker" --check --szs "$stage/$name.proof" > "$stage/$name.log" 2>&1
  grep -Fxq "% SZS status $status for $name.proof" "$stage/$name.log"
  grep -Fq "$detail" "$stage/$name.log"
}

reject() {
  local name=$1 edit=$2
  sed -e '/^tff(tv3,/!b' -e "$edit" "$stage/$case.proof" > "$stage/$name.proof"
  if cmp -s "$stage/$case.proof" "$stage/$name.proof"; then
    echo "$name did not change the proof" >&2
    exit 1
  fi
  check "$name" Unknown 'step=tv3 rule=arithmetic_lemma verdict=UNKNOWN'
}

for case in sign mean aliases; do
  sed -e '/^tff(impossible,/d' -e '/^tff(positive_y,/c\
tff(pos_type,type,pos:$int>$o).\
tff(positive_y,axiom,![T:$int] : (pos(T) => $less(0,T))).\
tff(goal,conjecture,~ pos(y)).
' "$fixture/$case.p" > "$stage/input"
  cp "$stage/input" "$stage/$case.input"
  timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$case.out" 2> "$stage/$case.trace"
  grep -q '^% SZS status Theorem ' "$stage/$case.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/$case.out" > "$stage/$case.proof"
  grep -Fq 'product(p1,' "$stage/$case.proof"
  check "$case" VerifiedGood 'step=tv3 rule=arithmetic_lemma verdict=VALID'
  reject "$case-forward" 's/product(p1, h[0-9]/product(p1, p1/'
  reject "$case-label" 's/product(p1,/product(q1,/'
  reject "$case-rule" 's/product(p1,/invented(p1,/'
  case "$case" in
    sign)
      reject wrong_cut 's/product(p1, h2, c2)/product(p1, h2, c1)/'
      reject unused 's/ sum(\[/ product(p2, h2, c2), sum([/'
      reject missing_factor 's/product(p1, h2, c2)/product(p1, h2)/'
      reject duplicate_row 's/ sum(\[/ product(p1, h2, c2), sum([/'
      reject quoted "s/product(p1, h2/product(p1, 'h2'/"
      reject strictness 's@(~ \$less.*@($less(0,$product(y,q)) | $less(q,0) | ~ $less(0,y)), introduced(tautology, [arithmetic_lemma, certificate([product(p1,h2,h3),sum([h1:1,p1:1],0)])])).@'
      ;;
    mean)
      reject rounding 's/p2:1\], 2)/p2:1], 3)/'
      reject wrong_weight 's/p1:1/p1:2/'
      ;;
    aliases)
      reject wrong_term 's/\$fot(u)/$fot(x)/'
      reject nested_term 's/\$fot(u)/$fot($product(u,u))/'
      reject unknown_term 's/\$fot(u)/$fot(missing)/'
      reject inequation 's/product(q1, h2/product(q1, h3/'
      reject wrong_chain 's/product(p8, p7/product(p8, p8/'
      reject wrong_sign 's/q2:-1/q2:1/'
      ;;
  esac
done
echo 'typed product certificate replay passed'
