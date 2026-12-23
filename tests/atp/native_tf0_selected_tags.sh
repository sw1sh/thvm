#!/usr/bin/env bash
# CHECKER [DIR (input + proof.p)]: an erased proof of ITP397_1 with sort tags.
set -euo pipefail
checker=$1
capture=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/ITP397_1}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=13
check() {
  timeout 18 "$checker" --check --szs "$stage/proof.p" > "$stage/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.check" || { tail -7 "$stage/$1.check"; exit 1; }
}
cp "$capture/"{input,proof.p} "$stage/"
check original VerifiedGood
grep -Fq 'erased TFF checked inputs=928' "$stage/original.check"
grep -Fq "erased TFF verified: $(grep -Ec '^(fof|cnf)\(' "$stage/proof.p") records" "$stage/original.check"
reject() {
  cp "$capture/"{input,proof.p} "$stage/"
  sed "$3" "$capture/$2" > "$stage/$2"
  if cmp -s "$stage/$2" "$capture/$2"; then echo "$1 edit missed"; exit 1; fi
  check "$1" 'Unknown|VerifiedBad'
}
reject leaf proof.p '/^fof(f424,/s/tag_sort1/tag_sort2/'
reject second proof.p '/^fof(f289,/s/tag_sort12/tag_sort4/'
reject all proof.p 's/tag_sort12/tag_sort99/g'
reject truth proof.p '/^fof(f646,/s/ = / != /'
reject origin input '/^tff(axiom424,/s/axiom424/renamed/'
reject wrong_file proof.p '/^fof(f424,/s/axiom424/axiom289/'
reject final proof.p '/\$false, inference(/s/\[[a-z0-9_]*, /[missing, /'
echo 'original TF0 tag reconstruction and controls passed'
