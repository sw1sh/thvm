#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1
  timeout 14 "$checker" --check --szs "$stage/proof.p" > "$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $2 " "$stage/$name.log" || ! grep -Fq "$3" "$stage/$name.log"; then
    cat "$stage/$name.log"
    exit 1
  fi
  echo "$name $2"
}

cat > "$stage/types" <<'P'
tff(k_type,type,k:$int).
tff(f_type,type,f:$int>$int).
P
cat "$stage/types" > "$stage/bounds"
cat >> "$stage/bounds" <<'P'
tff(bound,axiom,~ $less($sum(f(k),-1),0)).
tff(other,axiom,$less(f(k),1)).
P
cat > "$stage/proof.p" <<'P'
tff(shift,axiom,~ $less(f(k),1),inference(theory_normalization,[status(thm)],[file('input',bound)])).
tff(other_leaf,axiom,$less(f(k),1),file('input',other)).
tff(close,plain,$false,inference(resolution,[status(thm)],[shift,other_leaf])).
P
cp "$stage/bounds" "$stage/input"
check shifted VerifiedGood 'step=shift rule=theory_normalization verdict=VALID'
i=0
for edit in 's/-1/-2/' 's/f(k)/f(1)/' 's/~ //' 's/,-1),0/,-1),1/'; do
  sed "/^tff(bound,/$edit" "$stage/bounds" > "$stage/input"
  check "bound_$((++i))" Unknown 'step=shift rule=theory_normalization verdict=UNKNOWN'
done

cat "$stage/types" > "$stage/input"
cat >> "$stage/input" <<'P'
tff(notzero,axiom,0 != f(k)).
tff(zero,axiom,f(k) = 0).
P
cat > "$stage/equality" <<'P'
tff(symmetry,plain,(0 = f(k) | f(k) != 0),inference(arithmetic_tautology,[status(thm)],[theory(arithmetic)])).
tff(nonzero,axiom,0 != f(k),file('input',notzero)).
tff(reverse,plain,f(k) != 0,inference(resolution,[status(thm)],[symmetry,nonzero])).
tff(z,axiom,f(k) = 0,file('input',zero)).
tff(close,plain,$false,inference(resolution,[status(thm)],[reverse,z])).
P
cp "$stage/equality" "$stage/proof.p"
check symmetric VerifiedGood 'step=symmetry rule=arithmetic_tautology verdict=VALID'
sed '/^tff(symmetry,/s/!= 0/!= 1/' "$stage/equality" > "$stage/proof.p"
check endpoint Unknown 'step=symmetry rule=arithmetic_tautology verdict=UNKNOWN'
sed '/^tff(symmetry,/s/!= 0/= 0/' "$stage/equality" > "$stage/proof.p"
check polarity Unknown 'step=symmetry rule=arithmetic_tautology verdict=UNKNOWN'

fixture=$root/tests/atp/data/tfa/native_replay/positive-superposition
cp "$fixture/"{input,proof.p} "$stage"
check positive_target VerifiedGood 'step=p8 rule=superposition verdict=VALID'
grep -Fq 'step=p9 rule=superposition verdict=VALID' "$stage/positive_target.log"
sed '/^tff(p8,/s/power(2,0)/power(1,0)/' "$fixture/proof.p" > "$stage/proof.p"
check changed_context Unknown 'step=p8 rule=superposition verdict=UNKNOWN'
sed '/^tff(p8,/s/ = / != /' "$fixture/proof.p" > "$stage/proof.p"
check changed_sign Unknown 'step=p8 rule=superposition verdict=UNKNOWN'
sed '/^tff(p9,/s/1 = k/2 = k/' "$fixture/proof.p" > "$stage/proof.p"
check changed_value Unknown 'step=p9 rule=superposition verdict=UNKNOWN'
sed '/^tff(p9,/s/p8, c0/p8, c2/' "$fixture/proof.p" > "$stage/proof.p"
check wrong_parent Unknown 'step=p9 rule=superposition verdict=UNKNOWN'
