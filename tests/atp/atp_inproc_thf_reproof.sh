#!/usr/bin/env bash
# A THF refutation found in the first-order encoding is searched again on the
# problem's own terms with the formulas it cites (hol_reprove): the printed
# proof is that one and checks against the original.
# Usage: atp_inproc_thf_reproof.sh TPTP [CHECKER] [PROVER]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
export TPTP=${1:?TPTP directory}
checker=${2:-$root/bin/FindProof}
prover=${3:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
again=0
for name in 'ITP201^1' 'ITP245^1' 'ITP262^1' 'CSR149^3'; do
  cp "$TPTP/Problems/${name:0:3}/$name.p" "$d/input"
  THVM_TPTP_TRACE=1 "$prover" --proof --wall=15 "$d/input" >"$d/out" 2>"$d/trace"
  grep -q '^% SZS status Theorem' "$d/out" || { echo "$name: $(grep -m1 SZS "$d/out")"; exit 1; }
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$d/out" >"$d/proof"
  if grep -q '^hol: proved again' "$d/trace"; then
    again=$((again + 1))
    grep -q 'inference(ho_' "$d/proof" || { echo "$name: the encoding's proof was printed"; exit 1; }
  fi
  verdict=$(cd "$d" && THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 timeout 40 "$checker" --check --szs proof)
  [[ $verdict == *'SZS status VerifiedGood'* ]] || { echo "$name: $verdict"; exit 1; }
done
[[ $again -ge 2 ]] || { echo "only $again proved again"; exit 1; }
# A goal with no proof in the lanes keeps the encoding's proof.
name='SEU788^2'
THVM_TPTP_TRACE=1 "$prover" --proof --wall=15 "$TPTP/Problems/SEU/$name.p" >"$d/out" 2>"$d/trace"
grep -q '^% SZS status Theorem' "$d/out" && grep -q '^cnf(' "$d/out" || { echo "$name: no proof"; exit 1; }
echo "thf reproof: ok"
