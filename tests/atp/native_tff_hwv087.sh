#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/hwv087
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
check target VerifiedGood
grep -Fq 'erased TFF checked inputs=1777 nodes=16584' "$stage/target.check"
grep -Fq 'erased TFF verified: 3761 records' "$stage/target.check"
grep -Fq 'AVATAR definition shapes matched=648 claims=648' "$stage/target.check"
grep -Fq 'AVATAR component shapes matched=648 claims=648' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 869 clauses over 648 names (CDCL)' "$stage/target.check"
reject() {
  sed "$2" "$fixture/proof" > "$stage/$1.proof"
  ! cmp -s "$fixture/proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject missing '/^cnf(sat_ref,/s/ssp0, //'
grep -Eq 'Boolean CDCL clauses=868 names=[0-9]+ result=1' "$stage/missing.check"
reject wrong_parent '/^cnf(sat_ref,/s/ssp0, /p3211, /'
reject satisfied '/^cnf(sat_ref,/s/\[ssp0, .*/[ssp0]))./'
grep -Fq 'Boolean CDCL clauses=1 names=21 result=1' "$stage/satisfied.check"
reject status '/^cnf(sat_ref,/s/status(thm)/status(esa)/'
reject component '/^cnf(p3210,/s/~spl88/~spl89/'
reject antecedent '/^cnf(p42416,/s/p38570/p41950/'
reject unknown '/^cnf(p42416,/s/inference(resolution/inference(mystery/'
reject fact '/^fof(f400,/s/int_1/int_0/'
sed '/^tff(addAssertion,conjecture,/{n;n;n;s/v4(/~v4(/;}' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown

# Leave the proof body unchanged and add records before its final step.
cp "$fixture/input" "$stage/input"
awk '/^cnf\(sat_ref,/ {
  for (i=0;i<37200;i++) print "cnf(pad" i ",plain,$false)."
} { print }' "$fixture/proof" > "$stage/over.proof"
check over Unknown
grep -Fq 'erased TFF proof record limit: 40961' "$stage/over.check"
