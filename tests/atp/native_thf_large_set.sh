#!/bin/sh
set -eu
checker=$1
case "$checker" in
  /*) ;;
  *) checker="$(pwd)/$checker" ;;
esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT HUP INT TERM
pair=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/SEU615^1}
run() {
  (cd "$stage" && env THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 \
    timeout 15 "$checker" --check --szs "$1") > "$stage/$2" 2>&1
}
reject_source() {
  if cmp -s "$stage/$1" "$pair/proof.p" && cmp -s "$stage/input" "$pair/input"; then
    echo "$2 did not change a record"
    exit 1
  fi
  run "$1" "$2"
  grep -q 'SZS status Unknown' "$stage/$2"
  if grep -q 'tagged set source authenticated' "$stage/$2"; then
    cat "$stage/$2"
    exit 1
  fi
}
cp "$pair/input" "$stage/input"
cp "$pair/proof.p" "$stage/proof.p"
run proof.p positive
grep -q 'THF original index records=285' "$stage/positive"
grep -q 'tagged set source authenticated' "$stage/positive"
sed '/^fof(f0,/s/prop2set(ff)/prop2set(tt)/' "$pair/proof.p" > "$stage/truth.p"
reject_source truth.p wrong-truth
sed '/^fof(f0,/s/prop2setE, //' "$pair/proof.p" > "$stage/citation.p"
reject_source citation.p missing-citation
sed '/^fof(f0,/s/descr__Cong, dsetconstr__Cong/dsetconstr__Cong, descr__Cong/' \
  "$pair/proof.p" > "$stage/order.p"
reject_source order.p wrong-citation-order
sed 's/prop2set: \$o > \$i/prop2set: \$i > \$i/' "$pair/input" > "$stage/input"
reject_source proof.p wrong-constructor-type
cp "$pair/input" "$stage/input"
printf '\nthf(collision,type,tt:$i).\n' >> "$stage/input"
reject_source proof.p colliding-truth-symbol
cp "$pair/input" "$stage/input"
sed '/^fof(f0,/s/dsetconstr(A21,lam1)/dsetconstr(A21,tt)/' "$pair/proof.p" > "$stage/lambda.p"
reject_source lambda.p wrong-predicate
sed '/^thf(setoftrueEq,/,/^$/s/\$true/$false/' "$pair/input" > "$stage/input"
reject_source proof.p changed-predicate-original
cp "$pair/input" "$stage/input"
printf '\nthf(collision,type,lam1:$i).\n' >> "$stage/input"
reject_source proof.p colliding-predicate-symbol
reject_step() {
  if cmp -s "$stage/$1" "$pair/proof.p" && cmp -s "$stage/input" "$pair/input"; then
    echo "$2 did not change a record"
    exit 1
  fi
  run "$1" "$2"
  grep -q 'SZS status Unknown' "$stage/$2"
  grep -Fq "$3" "$stage/$2"
}
cp "$pair/input" "$stage/input"
cp "$pair/proof.p" "$stage/proof.p"
run proof.p positive
grep -q 'SZS status VerifiedGood' "$stage/positive"
grep -q 'THF tagged set source authenticated' "$stage/positive"
grep -q 'THF AVATAR witness matched: f0_sk' "$stage/positive"
grep -q 'THF AVATAR final conflict checked: 3 clauses over 2 names' "$stage/positive"
grep -q 'THF native replay verified: 19 records' "$stage/positive"
sed '/^fof(f0_sk,/s/\[sk0,sk1,/[sk1,sk0,/' "$pair/proof.p" > "$stage/order.p"
reject_step order.p wrong-witness-order 'THF AVATAR witness refused: f0_sk'
sed '/^fof(f0_sk,/s/,sk61\])]/])]/' "$pair/proof.p" > "$stage/missing.p"
reject_step missing.p missing-witness 'THF AVATAR witness refused: f0_sk'
sed '/^fof(f0_sk,/s/,sk61\])]/,emptyset])]/' "$pair/proof.p" > "$stage/shadowed.p"
reject_step shadowed.p colliding-witness 'THF AVATAR witness refused: f0_sk'
sed '/^fof(f0_sk,/s/sk9(A7)/sk9(A8)/g' "$pair/proof.p" > "$stage/dependency.p"
reject_step dependency.p changed-witness-dependency 'THF AVATAR witness refused: f0_sk'
sed '/^cnf(c292,/s/~in(sk61,sk60)/~in(sk61,sk61)/' "$pair/proof.p" > "$stage/cnf.p"
reject_step cnf.p wrong-cnf-clause 'THF native replay refused: c292 '
sed '/^cnf(sat_ref,/s/, sct7\]/]/' "$pair/proof.p" > "$stage/close.p"
reject_step close.p missing-conflict-premise 'THF native replay refused: sat_ref '
cat "$stage/positive"
