#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-power
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

# Close an instance of the actual lower bound independently of Skolemisation
# and the rest of the SWW662_2 proof. Keep both clauses produced from f2.
grep -E '^tff\((power_type|d_type|quotient),' "$fixture/input" >"$stage/base"
cat >>"$stage/base" <<'INPUT'
tff(nonneg,axiom,~ $less(3,0)).
tff(goal,conjecture,~ $less($sum($product(2,div1(3,2)),1),3)).
INPUT
cp "$stage/base" "$stage/input"
grep -E '^tff\((f2|c2|c3),' "$fixture/proof.p" >"$stage/base.p"
cat >>"$stage/base.p" <<'PROOF'
tff(bound, axiom, ~ $less(3,0), file('input', nonneg)).
tff(goal_leaf, conjecture, ~ $less($sum($product(2,div1(3,2)),1),3), file('input', goal)).
tff(negative, negated_conjecture, $less($sum($product(2,div1(3,2)),1),3), inference(negated_conjecture, [status(cth)], [goal_leaf])).
tff(lower, plain, ~ $less($sum($product(2,div1(3,2)),1),3), inference(resolution, [status(thm)], [c2,bound])).
tff(close, plain, $false, inference(resolution, [status(thm)], [lower,negative])).
PROOF

check() {
  local name=$1 status=$2 why=$3
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.log" || ! grep -Fq "$why" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}

reject() {
  sed "$2" "$stage/base.p" >"$stage/$1.p"
  check "$1" Unknown 'step=f2 rule=theory_normalization verdict=UNKNOWN'
}

check base VerifiedGood 'step=f2 rule=theory_normalization verdict=VALID'
grep -Fq 'step=c3 rule=cnf_transformation verdict=VALID' "$stage/base.log"
sed '/^tff(f2,/s/X0/N/g' "$stage/base.p" >"$stage/renamed.p"
check renamed VerifiedGood 'step=close rule=resolution verdict=VALID'
reject offset '/^tff(f2,/s/)),1),X0/)),2),X0/'
reject negative_offset '/^tff(f2,/s/)),1),X0/)),-1),X0/'
reject coefficient '/^tff(f2,/s/\$product(2,/$product(3,/'
reject function '/^tff(f2,/s/div1(/power1(/g'
reject argument '/^tff(f2,/s/div1(X0,2)/div1(2,X0)/'
reject guard '/^tff(f2,/s/\$less(X0,0)/$less(X0,1)/'
reject lower_sign '/^tff(f2,/s/~ (\$less(\$sum/($less($sum/'
reject upper_sign '/^tff(f2,/s/~ (\$less(X0,\$product/($less(X0,$product/'
reject upper_term '/^tff(f2,/s/\$less(X0,\$product/$less(2,$product/'
reject variable '/^tff(f2,/s/)),1),X0/)),1),0/'
reject new_binder '/^tff(f2,/s/X0:\$int/X0:$int,Y:$int/; /^tff(f2,/s/div1(X0,2)/div1(Y,2)/'
reject existential '/^tff(f2,/s/! \[X0/? [X0/'
reject wrong_source '/^tff(f2,/s/quotient/nonneg/'
sed '/^tff(quotient,/s/\$difference(X0,1)/$difference(X0,2)/' "$stage/base" >"$stage/input"
cp "$stage/base.p" "$stage/altered.p"
check altered Unknown 'step=f2 rule=theory_normalization verdict=UNKNOWN'
echo 'native typed quantified integer bound: ok'
