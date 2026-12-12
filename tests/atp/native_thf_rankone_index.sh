#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native-rankone-index
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status ${2:-Unknown} " "$stage/$1.check"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood
grep -Fq 'TH1 erased sources authenticated: 4 originals, 1 concrete instance' "$stage/original.check"
grep -Fq 'THF native replay verified: 19 records' "$stage/original.check"
grep -Fq 'TH1 original index records=20' "$stage/original.check"
grep -Fq 'TH1 source citations indexed: 4 leaves, 1 type instantiation' "$stage/original.check"

sed '/^fof(f13,/s@thm/iterate/ITERATE_CLAUSES_@thm/iterate/MONOIDAL_REAL_ADD_@' \
    "$fixture/proof.p" >"$stage/wrong_scheme.p"
check wrong_scheme
grep -Fq 'TH1 original citation refused: f13' "$stage/wrong_scheme.check"
sed '/^fof(f13,/s/\[type_instantiation\]/[type_instantiation, extra]/' \
    "$fixture/proof.p" >"$stage/unsupported_annotation.p"
check unsupported_annotation
grep -Fq 'polymorphism in the original profile' "$stage/unsupported_annotation.check"
sed '/^fof(f2,/s@thm/iterate/SUM_CLAUSES_0@thm/iterate/NEUTRAL_REAL_ADD_@' \
    "$fixture/proof.p" >"$stage/wrong_goal.p"
check wrong_goal
grep -Fq 'TH1 original citation refused: f2' "$stage/wrong_goal.check"

sed '/^fof(f13,/s/th1_symbol_2_10/th1_symbol_2_0/' \
    "$fixture/proof.p" >"$stage/wrong_concrete_instance.p"
check wrong_concrete_instance
grep -Fq 'TH1 erased source refused: f13' "$stage/wrong_concrete_instance.check"
sed '/^fof(f13,/s/(tt,/(ff,/' "$fixture/proof.p" >"$stage/wrong_truth_value.p"
check wrong_truth_value
grep -Fq 'TH1 erased source refused: f13' "$stage/wrong_truth_value.check"
sed '/^fof(f13,/s/A321,A410/A321,A510/' "$fixture/proof.p" >"$stage/wrong_application.p"
check wrong_application
grep -Fq 'TH1 erased source refused: f13' "$stage/wrong_application.check"
sed '/^cnf(p176,/s/\[c0, p175\]/[c0, c1]/' "$fixture/proof.p" >"$stage/wrong_closing_citation.p"
check wrong_closing_citation
grep -Fq 'THF native replay refused: p176 ' "$stage/wrong_closing_citation.check"

sed "/^thf('thm\/iterate\/NEUTRAL_REAL_ADD_/,/^$/s|( 'const/nums/NUMERAL' @ 'const/nums/_0' )|'const/nums/_0'|" \
    "$fixture/input" >"$stage/input"
check original
grep -Fq 'TH1 erased source refused: f1' "$stage/original.check"

long_name=$(awk 'BEGIN { printf "record_"; for (i = 0; i < 286; i++) printf "x" }')
sed "s@'thm/iterate/MONOIDAL_REAL_ADD_'@$long_name@" "$fixture/input" >"$stage/input"
sed "s@'thm/iterate/MONOIDAL_REAL_ADD_'@$long_name@" "$fixture/proof.p" >"$stage/long_name.p"
check long_name VerifiedGood
grep -Fq 'TH1 source citations indexed: 4 leaves, 1 type instantiation' "$stage/long_name.check"
sed "/^fof(f0,/s/$long_name/${long_name}y/" "$stage/long_name.p" >"$stage/changed_suffix.p"
check changed_suffix
grep -Fq 'TH1 original citation refused: f0' "$stage/changed_suffix.check"

echo 'strict TH1 original instances and erased premise replay: ok'
