#!/usr/bin/env bash
set -euo pipefail

checker=$1
fixture=$2
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
cp "$fixture/input" "$stage/input"

check() {
  local name=$1 status=$2 step=$3 verdict=$4
  timeout 14 "$checker" --check --szs "$stage/$name.proof" >"$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.log" ||
     ! grep -Fq "step=$step rule=superposition verdict=$verdict" "$stage/$name.log"; then
    echo "$name failed" >&2
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}
reject() {
  local proof=$1 name=$2 step=$3 edit=$4
  sed "/^tff($step,/$edit" "$stage/$proof.proof" >"$stage/$name.proof"
  if cmp -s "$stage/$proof.proof" "$stage/$name.proof"; then
    echo "ineffective mutation $name" >&2
    return 1
  fi
  check "$name" Unknown "$step" UNKNOWN
}

# Keep the checker bound to this copy of the input, even for nested SZS wrappers.
for name in attempt0 attempt1; do
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$fixture/$name.proof" >"$stage/$name.proof"
  check "$name" VerifiedGood p41 VALID
done
for id in p55 p58; do
  grep -Fq "step=$id rule=superposition verdict=VALID" "$stage/attempt0.log"
done
grep -Fq 'step=p46 rule=superposition verdict=VALID' "$stage/attempt1.log"

# One factor is rewritten. The untouched occurrence must still match.
reject attempt0 context p41 's/u0(\$sum(X0,-1),X1)/u0($sum(X0,-1),X0)/'
reject attempt0 substituted p41 's/\$product(X1,u0/$product(X0,u0/'
reject attempt0 missing_source_guard p41 's/\$less(0,\$sum(X0,-1)) | //'
reject attempt0 target_polarity p41 's/~ (\$less(0,X0))/($less(0,X0))/'
reject attempt0 wrong_guard_binding p41 's/\$less(0,\$sum(X0,-1))/$less(0,$sum(X1,-1))/'
reject attempt0 changed_predicate p41 's/u0(X0,X1) =/u1(X0,X1) =/'
reject attempt0 duplicate_extra p41 's/\$less(0,\$sum(X0,-1)) | /&$less(0,$sum(X0,-1)) | /'

# p55 contracts identical guards. p58 needs all three distinct guards.
reject attempt0 contracted_away p55 's/\$less(0,\$sum(-1,X0)) | //'
reject attempt0 contracted_wrong p55 's/\$sum(-1,X0)/$sum(-2,X0)/'
reject attempt0 fabricated p55 's/\$product(X1,X1)/$product(X1,1)/'
reject attempt0 source_offset p58 's/\$sum(-1,\$sum(X0,-1))/$sum(-1,$sum(X0,-2))/'
reject attempt0 omitted_target p58 's/~ (\$less(0,X0)) | //'
reject attempt0 missing_parent p58 's/\[p55, p31\]/[p31]/'

# Both identical occurrences are rewritten with the same instantiation.
reject attempt1 collapsed p41 's/u0(X1,X0)/u0(X0,X0)/'
reject attempt1 mixed_factor p41 's/\$product(X0,X0)/$product(X0,X1)/'
reject attempt1 wrong_sign p41 's/ = u0/ != u0/'
reject attempt1 merged_guards p46 's/\$less(0,\$sum(X1,-1))/$less(0,X1)/'
reject attempt1 opposite_guard p46 's/~ (\$less(0,\$sum(X1,-1)))/($less(0,$sum(X1,-1)))/'
reject attempt1 inconsistent p46 's/\$product(X0,X0),\$product(X0,X0)/$product(X0,X0),$product(X1,X1)/'
reject attempt1 wrong_source p46 's/\[p31, p42\]/[p31, c3]/'
echo 'native typed guarded product superposition: ok'
