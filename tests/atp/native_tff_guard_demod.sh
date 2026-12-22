#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/uwa/assumed
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

# Preserve the AVATAR branch of the reduced SWW662_2 proof. Its last split
# consumes the two individual commutations in Vampire's 1858 and 1933.
cat >"$stage/chain" <<'PROOF'
tff(f94, axiom, (! [X:$int,Y:$int] : $sum(X,Y) = $sum(Y,X)), introduced(theory_axiom, [])).
tff(c94, plain, (! [A:$int,B:$int] : $sum(A,B) = $sum(B,A)), inference(cnf_transformation, [status(thm)], [f94])).
tff(p1765, plain, ($less($sum(f(c),$uminus(1)),0) | $product(2,power(2,$sum(f(c),$uminus(1)))) = c | ~ (spl0)), inference(gaussian_variable_elimination, [status(thm)], [p23, theory(arithmetic)])).
tff(p1766, plain, ($less($sum(f(c),-1),0) | c = $product(2,power(2,$sum(f(c),-1))) | ~ (spl0)), inference(evaluation, [status(thm)], [p1765, theory(arithmetic)])).
tff(p1858, plain, (c = $product(2,power(2,$sum(f(c),-1))) | $less($sum(-1,f(c)),0) | ~ (spl0)), inference(demodulation, [status(thm)], [p1766, c94])).
tff(p1933, plain, (c = $product(2,power(2,$sum(-1,f(c)))) | $less($sum(-1,f(c)),0) | ~ (spl0)), inference(demodulation, [status(thm)], [p1858, c94])).
PROOF
sed 's/\$product(2,power(2,\$sum(f(c),\$uminus(1)))) = c/c = $product(2,power(2,$sum(-1,f(c))))/g' \
  "$fixture/input" >"$stage/input"
sed -e "/^tff(p24,/r $stage/chain" -e '/^tff(p24,/d' \
    -e 's/\$product(2,power(2,\$sum(f(c),-1))) = c/c = $product(2,power(2,$sum(-1,f(c))))/g' \
    -e 's/\$product(2,power(2,\$sum(f(c),-1))) != c/c != $product(2,power(2,$sum(-1,f(c))))/g' \
    -e 's/\$less(\$sum(f(c),-1),0)/$less($sum(-1,f(c)),0)/g' \
    -e '/^tff(ssp3,/s/\[p24,/[p1933,/' "$fixture/proof.p" >"$stage/original.p"

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.log"; then
    tail -10 "$stage/$name.log"
    return 1
  fi
}

reject() {
  local name=$1 step=$2 expr=$3
  sed "$expr" "$stage/original.p" >"$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    echo "unchanged mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  grep -Eq "typed step=$step .*verdict=UNKNOWN" "$stage/$name.log"
}

check original VerifiedGood
for step in f94 c94 p1765 p1766 p1858 p1933 ssp3 sat_ref; do
  grep -Eq "typed step=$step .*verdict=VALID" "$stage/original.log"
done
sed 's/\[p1766, c94\]/[c94, p1766]/;s/\[p1858, c94\]/[f94, p1858]/' \
  "$stage/original.p" >"$stage/reverse.p"
check reverse VerifiedGood

reject false_axiom f94 '/^tff(f94,/s/\$sum(Y,X)/$sum(X,X)/'
reject changed_renaming c94 '/^tff(c94,/s/\$sum(B,A)/$sum(A,A)/'
reject incorrect_evaluation p1766 '/^tff(p1766,/s/f(c),-1/f(c),-2/'
reject changed_equality p1766 '/^tff(p1766,/s/power(2,/power(3,/'
reject evaluation_sign p1766 '/^tff(p1766,/s/c = /c != /'
reject evaluation_guard p1766 '/^tff(p1766,/s/spl0/spl1/'
reject missing_theory p1766 '/^tff(p1766,/s/, theory(arithmetic)//'
reject wrong_theory p1766 '/^tff(p1766,/s/theory(arithmetic)/theory(equality)/'
reject missing_axiom p1858 '/^tff(p1858,/s/, c94//'
reject wrong_axiom p1858 '/^tff(p1858,/s/c94/c1/'
reject zero_changes p1858 '/^tff(p1858,/s/\$sum(-1,f(c))/$sum(f(c),-1)/'
reject two_changes p1858 '/^tff(p1858,/s/\$sum(f(c),-1)/$sum(-1,f(c))/'
reject changed_offset p1858 '/^tff(p1858,/s/\$sum(-1,f(c))/$sum(-2,f(c))/'
reject changed_guard p1858 '/^tff(p1858,/s/spl0/spl1/'
reject dropped_guard p1858 '/^tff(p1858,/s/ | ~ (spl0)//'
reject changed_sign p1858 '/^tff(p1858,/s/ | \$less/ | ~ $less/'
reject duplicate_residual p1933 '/^tff(p1933,/s/~ (spl0)/$less($sum(-1,f(c)),0)/'
reject positive_guard p1933 '/^tff(p1933,/s/~ (spl0)/spl0/'
reject changed_nested_term p1933 '/^tff(p1933,/s/power(2,/power(1,/'
reject skipped_first p1933 '/^tff(p1933,/s/p1858/p1766/'
reject bypass_split ssp3 '/^tff(ssp3,/s/p1933/p1858/'
echo 'native typed guarded evaluation and commutative demodulation: ok'
