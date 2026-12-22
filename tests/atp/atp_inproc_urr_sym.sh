#!/usr/bin/env bash
# CSR311_1 f185/f186 specialized to integers. With URR symmetry a reversed
# disequality participates in the final unit chain before superposition.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=32 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:select=14,avatar=0,urr=3,no_br=1,sup=0,bs_off=1,fsr=0,der=0,fd_mode=2,bd_mode=2,unfold_defs=0,tfa_simple=1,tha=1
cat >"$stage/input" <<'INPUT'
tff(aa,type,a:$int).
tff(bb,type,b:$int).
tff(ff,type,f:$int>$int).
tff(kk,type,k:($int*$int)>$int).
tff(rr,type,r:($int*$int)>$o).
tff(ee,axiom,![F:$int,E:$int] : (f(k(F,E))=F | ~r(E,F))).
tff(nn,axiom,![Y:$int] : a!=f(Y)).
tff(rr0,axiom,r(b,a)).
INPUT
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.log" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.log" || { tail -12 "$stage/$1.log"; exit 1; }
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}
run ordinary ''
run off ,urr_sym=0
cmp "$stage/ordinary.search" "$stage/off.search"
cmp "$stage/ordinary.proof" "$stage/off.proof"
grep -q 'inference(superposition,' "$stage/off.proof"
run symmetric ,urr_sym=1
grep -Fq 'a != f(X0)' "$stage/symmetric.proof"
grep -Fq 'f(k(a,b)) = a' "$stage/symmetric.proof"
grep -Fq '$false, inference(resolution, [status(thm)], [p5, c1])' "$stage/symmetric.proof"
test "$(grep -c 'inference(resolution,' "$stage/symmetric.proof")" -eq 2
if grep -q 'inference(superposition,' "$stage/symmetric.proof"; then
  exit 1
fi
sed 's/f(k(a,b)) = a/f(k(a,b)) = b/' "$stage/symmetric.proof" > "$stage/wrong.proof"
check wrong Unknown
sed 's/\[p5, c1\]/[p5, c2]/' "$stage/symmetric.proof" > "$stage/citation.proof"
check citation Unknown
sed 's/a != a/b != b/' "$stage/off.proof" > "$stage/variable.proof"
check variable Unknown
for opts in urr_sym=2 urr=1,urr_sym=1; do
  THVM_TPTP_LANE="$cfg,$opts" timeout 10 "$solver" --wall=5 "$stage/input" >"$stage/error" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error"
done
echo 'PASS symmetric equality resolution and ordinary guard'
