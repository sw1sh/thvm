#!/usr/bin/env bash
# A higher-order proof of a polymorphic problem cites the problem's own
# formulas, each use at a type marked as a type instantiation, and the checker
# builds the instances from the problem to compare.
#
# Usage: tests/atp/native_thf_type_instances.sh [bin/tptp_inproc [bin/FindProof]]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

verdict() {
  (cd "$1" && timeout 14 "$checker" --check --szs proof 2>&1) | sed -n 's/^% SZS status \([A-Za-z]*\) .*/\1/p' | head -1
}
expect() {
  local got
  got=$(verdict "$stage/$1")
  if [ "$got" != "$2" ]; then
    echo "$1: ${got:-no status}, expected $2" >&2
    cat "$stage/$1/proof" >&2
    exit 1
  fi
}
# change NAME SED: the first proof changed by hand must be refused.
change() {
  mkdir "$stage/$1"
  cp "$stage/two/input" "$stage/$1/input"
  sed "$2" "$stage/two/proof" > "$stage/$1/proof"
  if cmp -s "$stage/two/proof" "$stage/$1/proof"; then
    echo "$1: the change does not apply" >&2
    exit 1
  fi
  expect "$1" Unknown
}

mkdir "$stage/two" "$stage/general"
rules='thf(id_type, type, id: !>[A: $tType] : (A > A)).
thf(twice_type, type, twice: !>[A: $tType] : (A > A)).
thf(id_rule, axiom, ![A: $tType, X: A] : ((id @ A @ X) = X)).
thf(twice_rule, axiom, ![A: $tType, X: A] : ((twice @ A @ X) = (id @ A @ (id @ A @ X)))).'
# Instances at two types.
cat > "$stage/two/input" <<P
thf(list_type, type, list: \$tType > \$tType).
thf(data_type, type, data: \$tType).
$rules
thf(a_type, type, a: list @ data).
thf(b_type, type, b: data).
thf(goal, conjecture, ((twice @ (list @ data) @ a) = a) & ((id @ data @ b) = b)).
P
# A conjecture about every type.
printf '%s\n' "$rules" 'thf(goal, conjecture, ![A: $tType, X: A] : ((twice @ A @ X) = X)).' > "$stage/general/input"
for name in two general; do
  (cd "$stage/$name" && THVM_TPTP_LANE=hol-base timeout 14 "$solver" --proof --wall=9 input > out)
  grep -q '^% SZS status Theorem ' "$stage/$name/out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/$name/out" > "$stage/$name/proof"
  grep -q ',inference(ho_' "$stage/$name/proof"
  grep -q "file('input',id_rule),\[type_instantiation\]" "$stage/$name/proof"
  if grep -q 'th1_instance' "$stage/$name/proof"; then
    echo "$name: the proof cites a formula the problem does not have" >&2
    exit 1
  fi
  expect "$name" VerifiedGood
done

change unmarked 's/,\[type_instantiation\]//'
change other-formula "s/file('input',id_rule)/file('input',twice_rule)/"
change unknown-formula "s/file('input',id_rule)/file('input',id_law)/"
change other-statement "/file('input',id_rule)/s/^\(thf([a-z0-9]*,axiom,( \).*\( ),file(\)/\1\$false\2/"
# Two symbols of one type: the axiom about id stated about twice.
change other-symbol "/file('input',id_rule)/s/th1_symbol_0_1/th1_symbol_1_0/g"
# The same proof beside a problem whose axiom says less.
mkdir "$stage/weaker"
sed 's/^thf(id_rule, .*/thf(id_rule, axiom, ![A: $tType, X: A] : ((id @ A @ X) = (id @ A @ X)))./' "$stage/two/input" > "$stage/weaker/input"
cp "$stage/two/proof" "$stage/weaker/proof"
expect weaker Unknown
echo 'Type instance checks passed'
