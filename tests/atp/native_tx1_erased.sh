#!/usr/bin/env bash
# The second argument is the retained ITP267_4 supp directory with input and proof.p.
set -euo pipefail

checker=$1
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
pair=$2
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  (cd "$stage" && timeout 14 "$checker" --check --szs proof.p) >"$stage/$1.log" 2>&1
  if ! grep -Fxq "% SZS status $2 for proof.p" "$stage/$1.log"; then
    tail -10 "$stage/$1.log" >&2
    exit 1
  fi
}
reject() {
  cp "$pair/input" "$stage/input"
  cp "$pair/proof.p" "$stage/proof.p"
  sed -e "$3" "$pair/$2" >"$stage/$2"
  if cmp -s "$pair/$2" "$stage/$2"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
cp "$pair/input" "$stage/input"
cp "$pair/proof.p" "$stage/proof.p"
check original VerifiedGood
grep -Fq 'problem_formulas=10275 problem_declarations=1847 problem_unread=0' "$stage/original.log"
grep -Fq 'PCDBG erased TX1 checked' "$stage/original.log"
grep -Fq 'PCDBG erased TFF verified: 177 records' "$stage/original.log"
reject helper-name proof.p '/^fof(f397,/s/\[tx_let609\]/[tx_let612]/'
reject helper-body proof.p '/^fof(f397,/s/,na)))/,ma)))/'
reject helper-role proof.p '/^fof(f398,/s/, axiom,/, plain,/'
reject helper-file proof.p "/^fof(f397,/s/introduced(definition, .*/file('input',tx_let609_def))./"
reject helper-branch proof.p '/^fof(f399,/s/tx_value611 = ma/tx_value611 = lx/'
reject helper-guard proof.p '/^fof(f398,/s/tx_let609 =/tx_let612 =/'
reject original input '/^tff(conj_0,/,/^%/s/maxs = none(nat)/maxs != none(nat)/'
reject original-uncited input '/^tff(fact_0__/,/^%/s/ord_less(nat),ma/ord_less(nat),summary/'
reject helper-tag proof.p '/^fof(f478,/s/tag(nat_,/tag(num_,/'
reject conflict proof.p '/^cnf(p3374,/s/theory(equality)/theory(arithmetic)/'
reject false-conflict proof.p '/^cnf(p3374,/s/tx_value611/tx_value614/'
reject swapped-parent proof.p '/^cnf(p3264,/s/c784/c855/'
echo 'native TX1 original and helper replay passed'
