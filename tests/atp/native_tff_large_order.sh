#!/usr/bin/env bash
# The sample directory contains the retained proof.p and input pairs.
set -euo pipefail

checker=$1
pairs=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13

check() {
  timeout 18 "$checker" --check --szs "$stage/proof.p" > "$stage/$1.log" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.log" || { tail -10 "$stage/$1.log"; exit 1; }
}
pair() {
  base="$pairs/$1"
  cp "$base/input" "$stage/input"
  cp "$base/proof.p" "$stage/proof.p"
  check "$1" VerifiedGood
  grep -Fq 'PCDBG erased TFF verified:' "$stage/$1.log"
}
reject() {
  sed -e "$3" "$base/$2" > "$stage/$2"
  if cmp -s "$stage/$2" "$base/$2"; then
    echo "$1 control did not change $2"
    exit 1
  fi
  check "$1" 'Unknown|VerifiedBad'
  cp "$base/$2" "$stage/$2"
}

pair ITP314_1
reject guard proof.p '/^fof(f35,/s/tag_sort1/tag_sort2/'
reject real proof.p '/^fof(f40,/s/real_0/real_1/'
reject witness proof.p '/^fof(f35_sk,/s/sk0(A__questionmark_v0)/sk0(A__questionmark_v1)/'
reject cited proof.p '/^fof(f40,/s/axiom40/axiom41/'
reject predicate proof.p '/^fof(f40,/s/real_less/int_less/'
reject integer proof.p '/^fof(f41,/s/int_1/int_2/'
reject pivot proof.p '/^cnf(p3292,/s/c77, p3291/p3291, p3291/'
reject altered input '/^tff(axiom40,/,/^$/s/\$lesseq/\$less/'
echo 'tff(collision,type,real_less: ($real * $real) > $o).' >>"$stage/input"
check collision Unknown
if [[ ${3:-} != "mixed" ]]; then
  pair SWW068_1
  reject numeral proof.p '/^fof(f0,/s/int_12/int_11/'
  reject var proof.p '/^fof(f0_sk,/s/\[Z1,X5,/[Z1,Z1,/'
  reject theory proof.p '/^cnf(p1542,/s/theory(arithmetic)/theory(equality)/'
  reject dropped proof.p '/^cnf(p1542,/s/z3 = z5 | //'
  reject premise proof.p '/^cnf(p1542,/s/p1541/p1535/'
  reject different input 's/lesseq(a(Z1),12)/lesseq(a(Z1),11)/'
fi
echo 'strict typed order erasure controls passed'
