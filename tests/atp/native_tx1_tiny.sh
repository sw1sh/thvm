#!/usr/bin/env bash
# Strict erased TX1 replay with a small original and no external corpus.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8
check() {
  (cd "$stage" && timeout 12 "$checker" --check --szs proof.p) >"$stage/$1.log" 2>&1
  if ! grep -Fxq "% SZS status $2 for proof.p" "$stage/$1.log"; then
    tail -10 "$stage/$1.log" >&2
    exit 1
  fi
}
reject() {
  cp "$stage/input.orig" "$stage/input"
  cp "$stage/proof.p.orig" "$stage/proof.p"
  sed -e "$3" "$stage/$2.orig" >"$stage/$2"
  if cmp -s "$stage/$2.orig" "$stage/$2"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
cat >"$stage/input" <<'IN'
tff(ty,type,s:$tType).
tff(x_t,type,x:s).
tff(z_t,type,z:s).
tff(p_t,type,p: !>[A:$tType] : (A > $o)).
tff(seed,axiom,p(s,x)).
tff(goal,conjecture,$let(tmp:s,tmp:=x,$ite(p(s,tmp),tmp,z))=x).
IN
cat >"$stage/proof.p" <<'PROOF'
% SZS output start Proof for input
fof(f1, axiom, p(s_,x), file('input',seed)).
fof(n1, plain, p(s_,x), inference(nnf_transformation,[status(thm)],[f1])).
cnf(c1, plain, p(s_,x), inference(cnf_transformation,[status(esa)],[n1])).
fof(f2, conjecture, tx_value0 = x, file('input',goal)).
fof(g2, negated_conjecture, ~(tx_value0 = x), inference(negated_conjecture,[status(cth)],[f2])).
fof(n2, plain, tx_value0 != x, inference(nnf_transformation,[status(thm)],[g2])).
cnf(c2, plain, tx_value0 != x, inference(cnf_transformation,[status(esa)],[n2])).
fof(f3, axiom, ((p(s_,x) => tx_value0 = x) & (~p(s_,x) => tx_value0 = z)), introduced(definition,[new_symbols(definition,[tx_value0])])).
fof(n3, plain, ((~p(s_,x) | tx_value0 = x) & (p(s_,x) | tx_value0 = z)), inference(nnf_transformation,[status(thm)],[f3])).
cnf(c3, plain, (~p(s_,x) | tx_value0 = x), inference(cnf_transformation,[status(esa)],[n3])).
cnf(r, plain, tx_value0 = x, inference(resolution,[status(thm)],[c1,c3])).
cnf(end, plain, $false, inference(resolution,[status(thm)],[r,c2])).
% SZS output end Proof for input
PROOF
cp "$stage/input" "$stage/input.orig"
cp "$stage/proof.p" "$stage/proof.p.orig"
check original VerifiedGood
grep -Fq 'PCDBG erased TX1 checked' "$stage/original.log"
grep -Fq 'PCDBG erased TFF verified: 12 records' "$stage/original.log"
reject helper-name proof.p '/^fof(f3,/s/\[tx_value0\]/[tx_value1]/'
reject helper-file proof.p "/^fof(f3,/s/introduced(definition,.*/file('input',tx_value0_def))./"
reject unused-branch proof.p '/^fof(f3,/s/ = z/ = x/'
reject flipped-branch proof.p '/^fof(f3,/s/~p(s_,x)/p(s_,x)/'
reject original-let input 's/tmp:=x/tmp:=z/'
reject wrong-sort input 's/tmp:s/tmp:$o/'
reject altered-goal input 's/))=x/))=z/'
reject fabricated-helper proof.p 's/tx_value0/tx_value1/g'
reject freshness input '/^tff(seed,/i\
tff(clash,type,tx_value0:s).
'
echo 'tiny strict erased TX1 replay passed'
