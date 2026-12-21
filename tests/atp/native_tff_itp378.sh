#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/itp378
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$fixture/proof" > "$stage/$1.proof"
  ! cmp -s "$fixture/proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 70 records' "$stage/target.check"
reject quoted_symbol '/^fof(f191,/s/fun_app\$e/fun_app$b/'
reject file '/^fof(f191,/s/axiom199/axiom201/'
reject tag '/^fof(f8,/s/tag_sort2/tag_sort1/'
reject witness '/^fof(f8_sk,/s/sk1(/sk2(/'
reject parent '/^cnf(p7464,/s/c409/c414/'
reject unsupported '/^cnf(p7464,/s/resolution/unsupported/'

original() {
  sed "$2" "$fixture/input" > "$stage/input"
  ! cmp -s "$fixture/input" "$stage/input" || exit 1
  cp "$fixture/proof" "$stage/$1.proof"
  check "$1" Unknown
}
original input_name '/^tff(axiom199,/{n;s/fun_app\$e/fun_app$b/;}'
original reserved 's/valid_cert\$/tag_sort2$/g'
original leading 's/valid_cert\$/$valid_cert/g'
original missing_leaf 's/^tff(axiom199,/tff(uncited,/'
original malformed '/^tff(axiom199,/{n;s/valid_cert\$/ys$/;}'

fixture=$root/tests/atp/data/tfa/native_replay/itp319
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/matrix.proof"
check matrix VerifiedGood
grep -Fq 'erased TFF verified: 77 records' "$stage/matrix.check"
grep -Fq 'erased TFF sort=C$ tag=tag_sort4' "$stage/matrix.check"
reject matrix_symbol '/^fof(f29,/s/reduced_row_echelon_form\$/is_zero_row$/'
reject matrix_tag '/^fof(f28,/s/tag_sort4/tag_sort7/'
reject alias '/^fof(f28_sk,/s/sk0 != sk1/sk0 != sk0/'
reject pivot '/^cnf(p6267,/s/sk1/sk0/'
reject citation '/^cnf(p6268,/s/p6267/p6266/'
original reversed '/^tff(axiom29,/{n;s/^    /    ~ /;}'

# An uncited ill-typed formula beyond the proof step bound must be checked.
cp "$fixture/input" "$stage/input"
printf "%s\n" "tff(extra,axiom,'reduced_row_echelon_form$'(1))." >> "$stage/input"
check matrix Unknown

cp "$fixture/input" "$stage/input"
awk 'BEGIN { for (i=0;i<165;i++) print "tff(extra" i ",axiom,$true)." }' >> "$stage/input"
check matrix VerifiedGood
grep -Fq 'erased TFF checked inputs=1024' "$stage/matrix.check"
awk 'BEGIN { for (i=165;i<1189;i++) print "tff(extra" i ",axiom,$true)." }' >> "$stage/input"
check matrix VerifiedGood
grep -Fq 'erased TFF checked inputs=2048' "$stage/matrix.check"
# A proof replayed against an erased original has a separate record budget.
awk 'BEGIN { for (i=1189;i<48293;i++) print "tff(extra" i ",axiom,$true)." }' >> "$stage/input"
check matrix VerifiedGood
grep -Fq 'erased TFF checked inputs=49152' "$stage/matrix.check"
echo 'tff(extra48293,axiom,$true).' >> "$stage/input"
check matrix Unknown
grep -Fq 'erased TFF input record limit' "$stage/matrix.check"
cp "$fixture/input" "$stage/input"
awk 'BEGIN {
  # At 71 equalities per record, three nodes per equality suffice to
  # exceed the 2097152 node budget below the record cap.
  for (i=0;i<10000;i++) {
    printf "tff(pad%d,axiom,(",i
    for (j=0;j<70;j++) printf "1=1 & "
    print "1=1))."
  }
}' >> "$stage/input"
check matrix Unknown
grep -Fq 'erased TFF input node limit' "$stage/matrix.check"
