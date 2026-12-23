#!/usr/bin/env bash
# Nested existential quantifiers, each with an equation that defines its
# variable, as program verifiers write them. The one-point rule removes them
# one by one (tn_one_point, tools/atp_cli/tff_poly.c) and once normalized the
# rest of the formula again each time, for 3 s at 3000 quantifiers. The proof is
# checked at 300, within the checker's nesting limit.
#
# Usage: tests/atp/native_tff_nested_exists.sh [bin/FindProof] [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

# solve N: the problem with N quantifiers; its proof is in $d/out.
solve() {
  awk -v n="$1" 'BEGIN {
    print "tff(f_type,type,f: $int > $int)."
    print "tff(p_type,type,p: ( $int * $int ) > $o)."
    print "tff(none,axiom,! [X: $int] : ~ p(X,1) )."
    printf "tff(vc,axiom,"
    for (i = 1; i <= n; i++) printf "? [X%d: $int] : ( X%d = f(%d) & p(X%d,%d) & ", i, i, i, i, i
    printf "p(X%d,%d)", n, n
    for (i = 1; i <= n; i++) printf " )"
    print ")."
  }' > "$d/input"
  "$prover" --proof --wall=10 "$d/input" > "$d/out" 2>/dev/null || true
  grep -q '^% SZS status Unsatisfiable ' "$d/out" || { echo "$1: $(grep -m1 SZS "$d/out")"; exit 1; }
}

start=$(date +%s%N)
solve 3000
ms=$((($(date +%s%N) - start) / 1000000))
[[ $ms -lt 1500 ]] || { echo "3000 nested existentials took $ms ms"; exit 1; }
solve 300
verdict=$(THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_STRICT=1 timeout 13 \
  "$checker" --check --szs "$d/out" 2>/dev/null | grep -o 'Verified[A-Za-z]*\|Unknown' || true)
[[ $verdict == VerifiedGood ]] || { echo "proof: ${verdict:-no verdict}"; exit 1; }
echo 'native_tff_nested_exists: ok'
