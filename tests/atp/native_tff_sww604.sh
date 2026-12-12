#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww604
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 341 records' "$stage/target.check"
grep -Fq 'erased TFF SInE inputs=33 of 107' "$stage/target.check"
grep -Fq 'step=f13 rule=file verdict=VALID' "$stage/target.check"
grep -Fq 'final conflict checked: 45 clauses over 44 names' "$stage/target.check"
for id in p161 p170 p173; do
  grep -Fq "step=$id rule=duplicate_literal_removal verdict=VALID" "$stage/target.check"
done
test "$(grep -c 'rule=theory_flattening verdict=VALID' "$stage/target.check")" = 8
test "$(grep -c 'rule=gaussian_variable_elimination verdict=VALID' "$stage/target.check")" = 3

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject projection f13 's/= tag_uni(U1)/= U1/'
reject limit p459 's/bucket1(X1,X0)/bucket1(X1,int_0)/'
reject lower p454 's/~int_less(bucket1/int_less(bucket1/'
reject wrong_index p116 's/t2tb(X1)/t2tb(X2)/'
reject tagged f32 's/tag_map_key_lpoption_a1rp(Rho1)/Rho1/'
reject witness f32_sk 's/sk9,t2tb7(sk10)/sk9,t2tb7(sk9)/'
reject missing p161 's/, vppi14//'
reject dependency p161 's/vppi1, vppi2/vppi2, vppi1/'
reject unrelated p161 's/, vppi10/, vppi8, vppi10/'
reject source p161 's/c60, /c55, /'
reject status p161 's/status(thm)/status(esa)/'
reject wrong_rule p161 's/duplicate_literal_removal/definition_folding/'
reject untouched p161 's/sk7 != sF13/sk7 = sF13/'
reject collapse p161 's/,sF15,sF16/,sF14,sF16/'
reject repeated p161 's/int_less(sk2,int_0)/int_less(sk2,int_0) | int_less(sk2,int_0)/'
reject bound p170 's/int_less(sk8,sk2)/int_less(sk2,sk8)/'
reject discard p173 's/ | ~int_less(sk8,int_0)//'
reject replacement p174 's/sk8 != X2/sk2 != X2/'
reject branch p7217 's/ | ~spl139//'
reject premise sat_ref 's/ssp1086, //'
reject conclusion sat_ref 's/, sct131//'
for name in missing dependency unrelated source status wrong_rule untouched collapse repeated; do
  grep -Fq 'native replay refused: p161 ' "$stage/$name.check"
done
grep -Fq 'depth 3 source refused: f13' "$stage/projection.check"
grep -Fq 'Skolem tuple refused: f32_sk' "$stage/witness.check"
grep -Fq 'native replay refused: p170 ' "$stage/bound.check"
grep -Fq 'native replay refused: p173 ' "$stage/discard.check"

original() {
  sed "$2" "$fixture/input" > "$stage/input"
  if cmp -s "$fixture/input" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    exit 1
  fi
  cp "$stage/target.proof" "$stage/$1.proof"
  check "$1" Unknown
}
original array '/^tff(elts_def1,axiom,/,/^$/s/= U1/!= U1/'
original zero '/^tff(wP_parameter_clear,conjecture,/,$s/Rho = 0/Rho = 1/'
original constant '/^tff(const,axiom,/,/^$/s/= B1/= A1/'
original size '/^tff(length_def1,axiom,/,/^$/s/= U /= 0 /'
cp "$fixture/input" "$stage/input"
echo 'SWW604_2 strict replay passed'
