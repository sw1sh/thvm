#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/uwa
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2 step=$3
  timeout 14 "$checker" --check --szs "$stage/proof.p" >"$stage/$name.log" 2>&1
  grep -q "^% SZS status $status " "$stage/$name.log"
  grep -Fq "PCDBG typed step=$step" "$stage/$name.log"
}

verify() {
  check "$1" VerifiedGood 'p1736 rule=constrained_superposition verdict=VALID'
  grep -Fq 'step=p1737 rule=constrained_superposition verdict=VALID' "$stage/$1.log"
  grep -Fq 'step=p1765 rule=gaussian_variable_elimination verdict=VALID' "$stage/$1.log"
}

reject() {
  sed "$3" "$fixture/proof.p" >"$stage/proof.p"
  check "$1" Unknown "$2 rule=constrained_superposition verdict=UNKNOWN"
}

# Reduced SWW662_2. Both constrained inferences feed the final resolution.
cp "$fixture/"{input,proof.p} "$stage"
verify original
sed -e 's/\[p244,p389\]/[p389,p244]/' -e 's/\[p310,p389\]/[p389,p310]/' \
    -e '/^tff(p1736,/s/1 = c | 0 != f(c)/f(c) != 0 | c = 1/' \
    -e '/^tff(p1737,/s/f(c) != \$sum(X,1)/$sum(X,1) != f(c)/' \
    -e '/^tff(p1878,/s/0 != f(c)/f(c) != 0/' \
    "$fixture/proof.p" >"$stage/proof.p"
verify reverse

# The live successor proof lists the universal variables in first-use order.
sed '/^tff(p310,/s/T:\$int,A:\$int/A:$int,T:$int/' "$fixture/proof.p" >"$stage/permuted.p"
cp "$stage/permuted.p" "$stage/proof.p"
verify permuted
grep -Fq 'step=p310 rule=cnf_transformation verdict=VALID' "$stage/permuted.log"
reject_binders() {
  sed "$2" "$stage/permuted.p" >"$stage/proof.p"
  check "$1" Unknown 'p310 rule=cnf_transformation verdict=UNKNOWN'
}
reject_binders merged '/^tff(p310,/s/\$product(A,power(A,T)) = power(A,/$product(T,power(T,T)) = power(T,/'
reject_binders constant '/^tff(p310,/s/\$product(A,power(A,T)) = power(A,/$product(2,power(2,T)) = power(2,/'
reject_binders inconsistent '/^tff(p310,/s/\$less(T,0)/$less(A,0)/'
reject_binders changed_term '/^tff(p310,/s/\$sum(T,1)/$sum(T,2)/'
reject_binders nested '/^tff(p310,/s/A:\$int,T:\$int/A:$int] : ! [T:$int/'
sed '/^tff(p310,/s/cnf_transformation/nnf_transformation/' "$stage/permuted.p" >"$stage/proof.p"
check nonclausal_permutation Unknown 'p310 rule=nnf_transformation verdict=UNKNOWN'

sed 's/! \[X:\$int\] : (1 = power(X,0))/power(2,0) = 1/;s/power(2,f(c)) = c/c = power(2,f(c))/' \
  "$fixture/input" >"$stage/input"
sed 's/! \[Y:\$int\] : (1 = power(Y,0))/power(2,0) = 1/;s/power(2,f(c)) = c/c = power(2,f(c))/' \
  "$fixture/proof.p" >"$stage/proof.p"
verify ground

cp "$fixture/input" "$stage/input"
reject wrong_rhs p1736 '/^tff(p1736,/s/1 = c/1 = f(c)/'
reject dropped_constraint p1736 '/^tff(p1736,/s/ | 0 != f(c)//'
reject positive_constraint p1736 '/^tff(p1736,/s/0 !=/0 =/'
reject changed_application p1736 '/^tff(p1736,/s/f(c)/f(1)/'
reject wrong_base p1737 '/^tff(p1737,/s/power(2,X)/power(3,X)/'
reject changed_coefficient p1737 '/^tff(p1737,/s/\$sum(X,1)/$sum(X,2)/'
reject instantiated_parameter p1737 '/^tff(p1737,/s/! \[X:\$int\] : //; /^tff(p1737,/s/X/1/g'
reject dropped_guard p1737 '/^tff(p1737,/s/\$less(X,0) | //'
reject wrong_guard p1737 '/^tff(p1737,/s/\$less(X,0)/$less(X,1)/'
reject duplicate_constraint p1737 '/^tff(p1737,/s/\$less(X,0)/f(c) != $sum(X,1)/'
reject duplicate_guard p1737 '/^tff(p1737,/s/\$less(X,0)/$less(X,0) | $less(X,0)/'
reject wrong_source p1737 's/\[p310,p389\]/[p244,p389]/'
reject missing_source p1737 's/\[p310,p389\]/[p389]/'
reject duplicate_source p1737 's/\[p310,p389\]/[p389,p389]/'
reject extra_source p1737 's/\[p310,p389\]/[p310,p389,p244]/'
reject conjecture p1737 's/\[p310,p389\]/[p310,goal_leaf]/'
reject wrong_status p1737 '/^tff(p1737,/s/status(thm)/status(esa)/'

# Keep both file leaves bound when exercising the eligibility restrictions.
sed 's/power(2,f(c))/power(2,1)/' "$fixture/input" >"$stage/input"
reject two_numerals p1736 's/power(2,f(c))/power(2,1)/; /^tff(p1736,/s/0 != f(c)/0 != 1/'
sed 's/power(X,0)/power(X,c)/' "$fixture/input" >"$stage/input"
reject uninterpreted p1736 's/power(Y,0)/power(Y,c)/; /^tff(p1736,/s/0 != f(c)/c != f(c)/'
sed 's/power(X,0)/power(2,X)/' "$fixture/input" >"$stage/input"
reject unnecessary p1736 's/power(Y,0)/power(2,Y)/; /^tff(p1736,/s/0 != f(c)/f(c) != f(c)/'
sed 's/! \[X:\$int\] : (1 = power(X,0))/1 = power(c,0)/' "$fixture/input" >"$stage/input"
reject two_mismatches p1736 's/! \[Y:\$int\] : (1 = power(Y,0))/1 = power(c,0)/'
sed 's/power(X,0)/power(X,$sum(2,0))/;s/power(2,f(c))/power(2,$sum(2,1))/' \
  "$fixture/input" >"$stage/input"
reject same_head p1736 's/power(Y,0)/power(Y,$sum(2,0))/;s/power(2,f(c))/power(2,$sum(2,1))/; /^tff(p1736,/s/0 != f(c)/$sum(2,0) != $sum(2,1)/'
sed 's/power(X,0)/$sum(X,0)/;s/power(2,f(c))/$sum(2,f(c))/' "$fixture/input" >"$stage/input"
reject interpreted_root p1736 's/power(Y,0)/$sum(Y,0)/;s/power(2,f(c))/$sum(2,f(c))/'
sed 's/power(X,0)/power(X,1)/' "$fixture/input" >"$stage/input"
cp "$fixture/proof.p" "$stage/proof.p"
check changed_original Unknown 'p244 rule=file verdict=UNKNOWN'
echo 'native typed constrained superposition: ok'
