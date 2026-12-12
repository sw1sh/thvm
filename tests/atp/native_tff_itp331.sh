#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/itp331
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
check target VerifiedGood
grep -Fq 'erased TFF checked inputs=1608 nodes=16616' "$stage/target.check"
grep -Fq 'erased TFF verified: 213 records' "$stage/target.check"
grep -Fq 'erased TFF SInE exists_all inputs=387 of 912' "$stage/target.check"
grep -Fq 'erased TFF sort=N_a_fun$ tag=tag_sort8' "$stage/target.check"
grep -Fq 'erased TFF step=p11952 rule=superposition verdict=VALID' "$stage/target.check"
grep -Fq 'erased TFF step=p11950 rule=resolution verdict=VALID' "$stage/target.check"
grep -Fq 'erased TFF step=p11955 rule=demodulation verdict=VALID' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 3 clauses over 2 names' "$stage/target.check"
reject() {
  sed "$2" "$fixture/proof" > "$stage/$1.proof"
  ! cmp -s "$fixture/proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
# The unfiltered problem would use tag_sort1 for this sort.
reject mixed '/^fof(f204,/s/tag_sort8/tag_sort1/'
reject tag '/^fof(f204,/s/tag_sort8/tag_sort9/'
reject source '/^fof(f204,/s/axiom601/axiom594/'
reject skolem '/^cnf(p11922,/s/sk10/sk11/g'
reject witness 's/\[p11922, p11930\]/[p11930]/'
reject predicate 's/\[p1359, p11926\]/[p1359, p6103]/'
reject guard '/^cnf(p11950,/s/ | ~spl49//'
reject branch '/^cnf(p11950,/s/~spl49/~spl48/'
reject basis 's/\[p11954, c197\]/[p11954, c198]/'
reject rewrite 's/\[p11955_f1, p1370\]/[p11955_f1, p11950]/'
reject image 's/\[p11955_f2, p11950\]/[p11955_f2, p1370]/'
reject conflict 's/\[ssp69, sct45, sct51\]/[ssp69, sct45]/'
sed '/^tff(axiom601,axiom,/{n;n;n;s/ = / != /;}' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown
sed '/^tff(conjecture272,conjecture,/{n;s/ = / != /;}' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown
cp "$fixture/input" "$stage/input"
echo "tff(extra,axiom,'the$'(1) = 1)." >> "$stage/input"
check target Unknown
