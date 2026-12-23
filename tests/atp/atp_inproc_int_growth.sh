#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
fixture=$root/tests/atp/data/tfa/int-growth.p
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0,der=1,updr_off=1,fsr=0,bs_off=1,vpp.tgt=1,cnf=2,nm=0

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  grep -Fq 'tag_label(X0) = d' "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  if [ "$1" = enabled ]; then
    erased enabled.proof erased/growth-enabled.proof
  fi
  check "$1" VerifiedGood
}

run chain ',int_bijection=2'
grep -Fq 'pack(unpack(X0)) = tag_box(X0)' "$stage/chain.search"
run enabled ',int_bijection=3'
grep -Fq 'pack(unpack(X0)) = X0' "$stage/enabled.search"
if grep -Fq 'tag_box' "$stage/enabled.search"; then
  exit 1
fi
grep -Fq 'erased TFF infinite sorts=1' "$stage/enabled.check"
grep -Fq 'step=p25 rule=superposition verdict=VALID' "$stage/enabled.check"
grep -Fq 'erased TFF verified: 36 records' "$stage/enabled.check"
grep -Fq 'erased TFF verified: 52 records' "$stage/chain.check"
if grep -Fq "file('input', growth)" "$stage/enabled.proof"; then
  exit 1
fi

original() {
  sed "$2" "$fixture" > "$stage/input"
  if cmp -s "$fixture" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    exit 1
  fi
  cp "$stage/enabled.proof" "$stage/$1.proof"
  check "$1" Unknown
}
original omitted '/^tff(growth,/d'
original zero '/^tff(growth,/s/sum(1,/sum(0,/'
original exists '/^tff(growth,/s/! \[X:box\]/? [X:box]/'
original negative '/^tff(growth,/s/ = / != /'
original conditional '/^tff(growth,/s/: rank(L,next(X)) = \(.*\))\./: (L!=d => rank(L,next(X)) = \1))./'
original different '/^tff(growth,/s/rank(L,X)/unpack(X)/'
original altered_goal '/^tff(goal,/s/marked(c(d))/~marked(c(d))/'
