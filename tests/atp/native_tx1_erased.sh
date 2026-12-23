#!/usr/bin/env bash
# CHECKER [PROOF] [TPTP-ROOT]: an erased proof of ITP267_4.
set -euo pipefail

checker=$1
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
proof=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay/ITP267_4/proof.p}
problem=${3:-${TPTP:?supply the TPTP root as argument 3 or set TPTP}}/Problems/ITP/ITP267_4.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  (cd "$stage" && timeout 14 "$checker" --check --szs proof.p) >"$stage/$1.log" 2>&1
  if ! grep -Fxq "% SZS status $2 for proof.p" "$stage/$1.log"; then
    echo "$1 failed" >&2
    tail -10 "$stage/$1.log" >&2
    exit 1
  fi
}
reject() {
  local src=$proof
  [[ $2 == input ]] && src=$problem
  cp "$problem" "$stage/input"
  cp "$proof" "$stage/proof.p"
  sed -e "$3" "$src" >"$stage/$2"
  if cmp -s "$src" "$stage/$2"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
cp "$problem" "$stage/input"
cp "$proof" "$stage/proof.p"
check original VerifiedGood
grep -Fq 'problem_formulas=10275 problem_declarations=1847 problem_unread=0' "$stage/original.log"
grep -Fq 'PCDBG erased TX1 checked' "$stage/original.log"
grep -Fq 'PCDBG erased TFF verified: 83 records' "$stage/original.log"
reject helper-name proof.p '/^fof(f10887,/s/\[tx_let612\]/[tx_let609]/'
reject helper-body proof.p '/^fof(f10887,/s/,na))), introduced/,ma))), introduced/'
reject helper-role proof.p '/^fof(f10888,/s/, axiom,/, plain,/'
reject helper-file proof.p "/^fof(f10887,/s/introduced(definition, .*/file('input',tx_let612_def))./"
reject helper-branch proof.p '/^fof(f10889,/s/tx_value614 = ma/tx_value614 = lx/'
reject helper-guard proof.p '/^fof(f10888,/s/tx_let612 =/tx_let609 =/'
reject original input '/^tff(conj_0,/,/^%/s/maxs = none(nat)/maxs != none(nat)/'
reject original-uncited input '/^tff(fact_0__/,/^%/s/ord_less(nat),ma/ord_less(nat),summary/'
reject helper-tag proof.p '/^fof(f10893,/s/tag(nat_,/tag(num_,/'
reject closing-rule proof.p '/^cnf(p27726,/s/equality_resolution/resolution/'
reject false-conflict proof.p '/^cnf(p27725,/s/ != / = /'
reject swapped-parent proof.p '/^cnf(p27725,/s/p22753/c21169/'
reject wrong-helper proof.p '/^cnf(p22747,/s/p22740/p22734/'
echo 'native TX1 original and helper replay passed'
