#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/thf/native_replay/num636
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=20
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2 diagnostic=$3
  timeout 26 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  grep -q "^% SZS status $status " "$stage/$name.log"
  grep -Fq "$diagnostic" "$stage/$name.log"
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood 'THF native replay verified: 104 records'

sed '/^fof(f10,/s/tag_nat(X) = tag_nat(Y1)/tag_nat(X) != tag_nat(Y1)/' \
  "$fixture/proof.p" >"$stage/helper.p"
check helper Unknown 'THF equality helper refused:'

sed '/^cnf(sat_ref,/s/, sct2,/,/' "$fixture/proof.p" >"$stage/closure.p"
check closure Unknown 'cited AVATAR clauses do not establish a bounded Boolean contradiction'

sed '/^fof(f5_neg,/c\
fof(f5_neg, negated_conjecture, ~ (suc(x) = x), inference(nnf_transformation, [status(thm)], [f5])).
' "$fixture/proof.p" >"$stage/goal_role.p"
check goal_role Unknown 'bad step: f5_neg (the refutation uses the conjecture as a premise'

cp "$fixture/proof.p" "$stage/binding.p"
sed '/^thf(ax3,/,/^$/s/!= n_1/= n_1/' "$fixture/input" >"$stage/input"
check binding Unknown 'THF original binding refused: step=f3 source=ax3'

echo 'native strict THF replay: ok'

fixture=$root/tests/atp/data/thf/native_replay/num816
cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/induction.p"
check induction VerifiedGood 'THF native replay verified: 50 records'
grep -Fq 'THF unfolded 2 definitions into cTHM406' "$stage/induction.log"
grep -Fq 'THF AVATAR witness matched: f0_sk' "$stage/induction.log"

sed 's/cODD1_def, cEVEN1_def/cEVEN1_def, cODD1_def/' "$fixture/proof.p" >"$stage/reordered.p"
sed 's/cODD1_def, cEVEN1_def/cODD1_def, cODD1_def/' "$fixture/proof.p" >"$stage/repeated.p"
sed 's/, \[definition_unfolding.*$/)./' "$fixture/proof.p" >"$stage/omitted.p"
sed 's/cODD1_def, cEVEN1_def/cODD1_def, cS_type/' "$fixture/proof.p" >"$stage/wrong_source.p"
sed '/definition_unfolding/s/\])\.$/], [extra])./' "$fixture/proof.p" >"$stage/extra.p"
for bad in reordered repeated omitted wrong_source extra; do
  check "$bad" Unknown 'THF definition unfolding refused'
done
cp "$fixture/proof.p" "$stage/changed_definition.p"
sed 's/~ ( cEVEN1 @ Xn )/( cEVEN1 @ Xn )/' "$fixture/input" >"$stage/input"
check changed_definition Unknown 'THF original binding refused: step=f0 source=cTHM406'
cp "$fixture/proof.p" "$stage/cycle.p"
sed 's/~ ( cEVEN1 @ Xn )/~ ( cODD1 @ Xn )/' "$fixture/input" >"$stage/input"
check cycle Unknown 'THF definition unfolding refused'
echo 'native strict THF definition replay: ok'
sed '/^thf(cEVEN1_def,/,/^$/s/Xn/Xx/g' "$fixture/input" > "$stage/input"
grep -qF '^ [Xx: $i]' "$stage/input"
cp "$fixture/proof.p" "$stage/shadowed-binder.p"
check shadowed-binder VerifiedGood 'THF native replay verified: 50 records'

awk '
  /~ \( cEVEN1 @ Xn \)/ {
    printf "          ( "
    for (i = 0; i < 80; i++) {
      printf "$true & "
    }
    print "~ ( cEVEN1 @ Xn ) ) ) ) )."
    next
  }
  { print }
' "$fixture/input" > "$stage/input"
test "$(wc -c < "$stage/input")" -lt 16384
cp "$fixture/proof.p" "$stage/flat-rhs.p"
check flat-rhs Unknown 'THF definition unfolding refused'
