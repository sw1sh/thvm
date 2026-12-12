#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$here/data/inproc_lanes/introduced.p" "$tmp/input"
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:select=0,sup=1,avatar=0,discount=1,awr=1:0,nwc10=10,lpo=0,kws=0,drc=2,fd_mode=1,bd_mode=1
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg,$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  grep -Fqx "[TG] functions: $3" "$tmp/$name.trace"
  if [ "$4" = fold ]; then
    grep -Fq 'inference(definition_folding,' "$tmp/$name.proof"
  else
    grep -Fq "$4 [demod " "$tmp/$name.trace"
    grep -Fq 'inference(demodulation,' "$tmp/$name.proof"
  fi
}
# The witness occurs three times, f twice and a once. With unit KBO weights
# the equation between the two unary symbols orients by precedence alone.
run ordinary sp=1 'sk0/1:1 f/1:1 a/0:1' '~p(sk0(a),X0)'
run disabled sp=1,spb=0 'sk0/1:1 f/1:1 a/0:1' '~p(sk0(a),X0)'
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
run intro sp=1,spb=5 'f/1:1 a/0:1 sk0/1:1' 'p(f(X0),f(X0))'
# At equal arity the generated label wins the ordinary tie. Suppressing
# introduced symbols puts sk0 below both original symbols.
run arity sp=3 'a/0:1 f/1:1 sk0/1:1' 'p(f(X0),f(X0))'
run non_intro sp=3,spb=4 'sk0/1:1 a/0:1 f/1:1' '~p(sk0(a),X0)'
run tgt_intro sp=1,vpp.tgt=2,spb=5 'f/1:1 a/0:1 sk0/1:1 sF0/0:1' fold
run tgt_non_intro sp=1,vpp.tgt=2,spb=4 'sk0/1:1 sF0/0:1 f/1:1 a/0:1' fold
for bad in -1 6 256; do
  THVM_TPTP_LANE="$cfg,spb=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
mkdir "$tmp/changed"
sed 's/Y=f(X)/Y=g(X)/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/intro.proof" "$tmp/changed/proof"
timeout 14 "$checker" --check --szs "$tmp/changed/proof" > "$tmp/changed/check" 2>&1
grep -q '^% SZS status VerifiedBad ' "$tmp/changed/check"
echo 'inproc introduced symbol precedence: ok'
