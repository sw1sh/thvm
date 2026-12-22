#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-power
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.log"
}

cat >"$stage/noise" <<'DATA'
tff(item_type,type,item:$tType).
tff(box_type,type,box:item>$int).
tff(k_type,type,k:item).
tff(mark_type2,type,mark:item>$o).
tff(unused,axiom, ! [Y:item] : (mark(Y) => box(Y) = 1)).
tff(k_mark,axiom,mark(k)).
DATA
cat "$stage/noise" "$fixture/input" > "$stage/base"
cp "$stage/base" "$stage/input"
cp "$fixture/proof.p" "$stage/valid.p"
check valid VerifiedGood
grep -Fq 'problem_formulas=7 problem_declarations=7 problem_unread=0' "$stage/valid.log"

reject_input() {
  sed "$2" "$stage/base" > "$stage/input"
  cp "$stage/valid.p" "$stage/$1.p"
  check "$1" Unknown
}
reject_input missing_sort '/^tff(item_type,/d'
reject_input ill_sorted '/^tff(k_mark,/s/mark(k)/mark(1)/'
reject_input unbound '/^tff(unused,/s/box(Y)/box(Z)/'
reject_input unknown_symbol '/^tff(unused,/s/box(Y)/other(Y)/'
reject_input second_goal '/^tff(k_mark,/s/axiom/conjecture/'
reject_input altered '/^tff(zero,/s/= 1/= 2/'
reject_input repeated_name '/^tff(unused,/s/unused/zero/'
reject_input colliding_witness 's/box/sk0/g'
reject_input bad_domain '/^tff(power_type,/s/\$int\*\$int/item*$int/'

cp "$stage/base" "$stage/input"
sed '/^tff(f0,/s/, zero)/, unused)/' "$stage/valid.p" > "$stage/foreign.p"
check foreign Unknown
grep -Fq 'step=f0 rule=file verdict=UNKNOWN' "$stage/foreign.log"
sed 's/sk0/box/g' "$stage/valid.p" > "$stage/redeclare.p"
check redeclare Unknown
sed '/^tff(p107,/s/sk1/box(1)/g' "$stage/valid.p" > "$stage/ill_typed_lemma.p"
check ill_typed_lemma Unknown
grep -Fq 'step=p107 verdict=UNKNOWN reason=clause or type' "$stage/ill_typed_lemma.log"
sed '/^tff(p107,/s/arithmetic_tautology/unsupported_rule/' "$stage/valid.p" > "$stage/unsupported.p"
check unsupported Unknown
echo 'native typed mixed original: ok'
