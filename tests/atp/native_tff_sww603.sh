#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww603
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 176 records' "$stage/target.check"
grep -Fq 'erased TFF named CNF parent=f33_sk name=def0 arity=2 clauses=5' "$stage/target.check"
grep -Fq 'final conflict checked: 18 clauses over 17 names' "$stage/target.check"
for id in c45 c49 c47 c44 c43; do
  grep -Fq "step=$id rule=cnf_transformation verdict=VALID" "$stage/target.check"
done
sed '/^cnf(c45,/s/X1/Y/g' "$stage/target.proof" > "$stage/rename.proof"
check rename VerifiedGood
sed 's/def0(/other9(/g; s/\[def0\]/[other9]/g' "$stage/target.proof" > "$stage/shift.proof"
check shift VerifiedGood

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject omitted c45 's/, new_symbols(definition, \[def0\])//'
reject owner c45 's/\[def0\]/[def1]/'
reject kind c45 's/new_symbols(definition/new_symbols(skolem/'
reject nested c45 's/\[def0\]/[def0(foo)]/'
reject extra c45 's/\[def0\]/[def0,def1]/'
reject unrelated c45 's/cnf_transformation/unknown_rule/'
reject status c45 's/status(esa)/status(thm)/'
reject duplicate c47 's/status(esa)/status(esa), new_symbols(definition, [def0])/'
reject wrong_parent c49 's/f33_sk/f19_sk/'
reject wrong_sign c47 's/~mem/mem/'
reject swap c44 's/def0(X0,X1)/def0(X1,X0)/'
reject repeat c43 's/def0(X0,X1)/def0(X0,X0)/'
reject missing_arg c45 's/def0(X0,X1)/def0(X0)/'
reject ground c45 's/def0(X0,X1)/def0(tree,X1)/'
reject arity sdef2 's/def0(tree,t2tb1(sk13))/def0(tree)/'
reject component p122 's/sk13/sk16/'
reject witness f33_sk 's/sk3(A,Z)/sk3(Z,A)/'
reject split ssp0 's/, sdef2//'
reject first sat_ref 's/\[ssp0, /[/'
for id in ssp13 ssp14 ssp20 ssp45 ssp46 ssp59 ssp60 ssp65 ssp155 ssp178 sct0 sct34 sct40 sct45 sct62 sct80; do
  reject "drop-$id" sat_ref "s/, $id,/,/"
done
reject last sat_ref 's/, sct86//'
sed '/^tff(distinct_inversion,axiom,/,/^$/s/~ mem(A,X,L)/mem(A,X,L)/' "$fixture/input" > "$stage/input"
if cmp -s "$stage/input" "$fixture/input"; then
  exit 1
fi
check target Unknown
cat "$fixture/input" > "$stage/input"
echo 'tff(collision,type,def0:(ty * uni)>$o).' >> "$stage/input"
check target Unknown
echo 'SWW603_2 named CNF, AVATAR and original-input replay controls passed'
