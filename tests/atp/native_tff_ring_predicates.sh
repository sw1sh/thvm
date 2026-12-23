#!/usr/bin/env bash
# Captured mixed integer arithmetic and predicate certificate.
# CHECKER [DIR (input + proof.p)] [TPTP-ROOT]
set -euo pipefail
checker=$1
pair=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/SWX100_1}
corpus=${3:-${TPTP:?supply the TPTP root as argument 3 or set TPTP}}
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/Axioms"
cp "$pair/input" "$stage/input.orig"
cp "$pair/proof.p" "$stage/proof.p.orig"
cp "$corpus/Axioms/SWV014_0.ax" "$stage/Axioms/SWV014_0.ax.orig"
cd "$stage"
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_DBG=1
export THVM_PROOFCHECK_WALL=8 TPTP="$stage"
check() {
  cp input.orig input
  cp proof.p.orig proof.p
  cp Axioms/SWV014_0.ax.orig Axioms/SWV014_0.ax
  verdict=VerifiedGood
  if [[ $# -gt 1 ]]; then
    sed "$3" "$2.orig" >"$2"
    cmp -s "$2.orig" "$2" && { echo "mutation $1 had no effect"; exit 1; }
    verdict=Unknown
  fi
  timeout 12 "$checker" --check --szs proof.p >"$1.log" 2>&1
  grep -Fxq "% SZS status $verdict for proof.p" "$1.log" || { tail -12 "$1.log"; exit 1; }
}
check original
grep -Fq 'typed ring predicates verified: 37 records' original.log
check original-square input '/^tff(formula_5_/,/^$/s/\$sum(I_i,1)/$sum(I_i,2)/'
check original-inductive input '/^tff(formula_7_/,/^$/s/\$sum(N_i,1)/$sum(N_i,2)/'
check signature Axioms/SWV014_0.ax 's/f__integer__: \$int > general/f__integer__: symbol > general/'
check bad-coefficient proof.p '/^tff(f20,/s/\$product(2,I_i)/$product(3,I_i)/'
check uncancelled proof.p '/^tff(f21,/s/\$less(N_i,/$less($sum(N_i,1),/'
check wrong-rule proof.p '/^tff(p135,/s/inference(demodulation/inference(unsupported/'
check wrong-parent proof.p '/^tff(p88,/s/p77, c89/p77, c90/'
check wrong-witness proof.p '/^tff(f22_sk,/s/bind(I_i,sk27)/bind(I_i,sk26)/'
check swapped-scope proof.p '/^tff(f22_sk,/s/f__integer__(X2)/f__integer__(sk27)/'
check witness-sort proof.p '/^tff(proof_witness_26,/s/\$int/general/'
check reused-name proof.p 's/sk26/a_i/g'
check false-lemma proof.p '/^tff(p146,/s/\$sum(1,sk26)/$sum(-1,sk26)/'
check wrong-arithmetic-argument proof.p '/^tff(p146,/s/\$product(sk27,sk27)/$product(sk27,sk26)/'
check wrong-theory proof.p '/^tff(p146,/s/theory(arithmetic)/theory(equality)/'
check false-addition proof.p '/^tff(f33,/s/\$sum(Y,Z)/$sum(Y,Y)/'
check bad-rewrite proof.p '/^tff(p69,/s/\$sum(1,sk27)/$sum(1,sk26)/'
check bad-pivot proof.p '/^tff(p135_f0,/s/\$less(sk27,0)/$less(sk26,0)/'
check dropped-side proof.p '/^tff(p135_f0,/s/\$less(sk27,0) | //'
check wrong-role proof.p '/^tff(f21,/s/axiom/conjecture/'
check wrong-status proof.p '/^tff(c83,/s/status(esa)/status(thm)/'
check trailing-annotation proof.p '/^tff(p146,/s/))\.$/),[])./'
check unauthorized-citation proof.p '/^tff(p146,/s/theory(arithmetic)/theory(arithmetic),f22/'
check false-end proof.p '/^tff(p148,/s/p147, p70/p137, p70/'
echo 'strict typed arithmetic with predicate arguments passed'
