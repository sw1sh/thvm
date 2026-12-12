#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww635
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'erased TFF SInE inputs=34 of 76' "$stage/target.check"
grep -Fq 'erased TFF integer bijections=1' "$stage/target.check"
grep -Fq 'step=f33_sk rule=skolemisation verdict=VALID' "$stage/target.check"
grep -Fq 'step=p295 rule=duplicate_literal_removal verdict=VALID' "$stage/target.check"
grep -Fq 'step=p120 rule=definition_folding verdict=VALID' "$stage/target.check"
grep -Fq 'final conflict checked: 41 clauses over 40 names' "$stage/target.check"
grep -Fq 'erased TFF verified: 246 records' "$stage/target.check"
grep -Fq 'step=p5747 rule=arithmetic_tautology verdict=VALID' "$stage/target.check"
reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject missing_tag f33 's/tag_map_int_int(Col)/Col/'
reject restored_tag f18 's/= J)/= tag_uni(J))/'
reject dependency f33_sk 's/sk21(T)/sk21(I)/g'
reject last_witness f33_sk 's/int_less(sk25,sk23)/int_less(sk24,sk23)/'
reject truncated f33_sk 's/,sk24,sk25\]/,sk24]/'
reject duplicate f33_sk 's/,sk24,sk25\]/,sk24,sk24]/'
reject reordered f33_sk 's/,sk24,sk25\]/,sk25,sk24]/'
reject oversized f33_sk 's/,sk25\]/,sk25,sk26,sk27,sk28,sk29,sk30,sk31,sk32,sk33,sk34,sk35,sk36,sk37]/'
reject stale f33_sk 's/sk25\]/int_1]/'
reject coalesce p295 's/remove(X0,X1,X2)/remove(X0,X1,X1)/'
reject omission p295 's/~sort1(X0,X1) | //'
reject polarity p295 's/~sort1/sort1/'
reject parent p295 's/\[c11\]/[c11_pre]/'
reject attribution p295 's/status(thm)/status(esa)/'
reject unsupported p295 's/duplicate_literal_removal/unknown_removal/'
reject unfold p120 's/sk19/sk10/'
reject missing_equality p120 's/, c78//'
reject missing_definition p120 's/, vppi0//'
reject fold_term p120 's/sF0/sF8/'
reject fold_variable p120 's/t2tb1(X0)/t2tb1(X1)/'
reject wrong_sort p5747 's/sk19/sk20/g'
reject offset p5747 's/int_1/int_2/'
reject pivot p5748 's/p757/p71/'
reject guard sct389 's/ | ~spl1122//'
reject conclusion sat_ref 's/, sct389//'
for name in dependency last_witness truncated duplicate reordered oversized stale; do
  grep -Fq 'Skolem tuple refused: f33_sk' "$stage/$name.check"
done
for name in coalesce omission polarity parent attribution unsupported; do
  grep -Fq 'native replay refused: p295 ' "$stage/$name.check"
done
for name in unfold missing_equality missing_definition fold_term fold_variable; do
  grep -Fq 'native replay refused: p120 ' "$stage/$name.check"
done
for name in wrong_sort offset; do
  grep -Fq 'native replay refused: p5747 ' "$stage/$name.check"
done

original() {
  sed "$2" "$fixture/input" > "$stage/input"
  if cmp -s "$fixture/input" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    exit 1
  fi
  cp "$stage/target.proof" "$stage/$1.proof"
  check "$1" Unknown
}
original left 's/tb2t1(t2tb1(I)) = I/tb2t1(t2tb1(I)) = 0/'
original right 's/t2tb1(tb2t1(J)) = J/t2tb1(tb2t1(J)) != J/'
original goal 's/K2 = \$sum(K1,1)/K2 = $sum(K1,2)/'
original sort 's/tb2t1(t2tb1(I)) = I/tb2t1(t2tb1(I)) = t2tb1(I)/'
cp "$fixture/input" "$stage/input"
echo 'SWW635_2 strict replay passed'
