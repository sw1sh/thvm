#!/usr/bin/env bash
# Strict erased TF1 input scopes and size limits. An optional second
# argument is a directory containing ITP010_7 and ITP021_7 proof pairs.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=12
check() {
  (cd "$stage" && timeout 15 "$checker" --check --szs proof.p) >"$stage/$1.log" 2>&1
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
tff(ty2,type,t:$tType).
tff(a_t,type,a:s).
tff(b_t,type,b:t).
tff(p_t,type,p: !>[A:$tType] : (A > $o)).
tff(q_t,type,q: !>[A:$tType] : (A > $o)).
tff(shadow,axiom,![X:s] : (p(s,X) => ![X:t] : q(t,X))).
tff(seed,axiom,p(s,a)).
tff(goal,conjecture,q(t,b)).
IN
cat >"$stage/proof.p" <<'PROOF'
% SZS output start Proof for input
fof(f1, axiom, (! [X] : (p(s_,X) => ! [Y] : q(t_,Y))), file('input',shadow)).
fof(n1, plain, (! [X] : (~p(s_,X) | ! [Y] : q(t_,Y))), inference(nnf_transformation,[status(thm)],[f1])).
fof(k1, plain, (! [X,Y] : (~p(s_,X) | q(t_,Y))), inference(skolemisation,[status(esa)],[n1])).
cnf(c1, plain, ~p(s_,X0) | q(t_,X1), inference(cnf_transformation,[status(esa)],[k1])).
fof(f2, axiom, p(s_,a), file('input',seed)).
fof(n2, plain, p(s_,a), inference(nnf_transformation,[status(thm)],[f2])).
cnf(c2, plain, p(s_,a), inference(cnf_transformation,[status(esa)],[n2])).
fof(f3, conjecture, q(t_,b), file('input',goal)).
fof(g3, negated_conjecture, ~q(t_,b), inference(negated_conjecture,[status(cth)],[f3])).
fof(n3, plain, ~q(t_,b), inference(nnf_transformation,[status(thm)],[g3])).
cnf(c3, plain, ~q(t_,b), inference(cnf_transformation,[status(esa)],[n3])).
cnf(r, plain, q(t_,X0), inference(resolution,[status(thm)],[c1,c2])).
cnf(end, plain, $false, inference(resolution,[status(thm)],[r,c3])).
% SZS output end Proof for input
PROOF
cp "$stage/input" "$stage/input.orig"
cp "$stage/proof.p" "$stage/proof.p.orig"
check original VerifiedGood
grep -Fq 'PCDBG erased TFF verified: 13 records' "$stage/original.log"
reject capture proof.p '/^fof(f1,/s/q(t_,Y)/q(t_,X)/'
reject inner-sort input 's/\[X:t\]/[X:s]/'
reject duplicate input 's/\[X:t\]/[X:t,X:t]/'
reject shadow-type input 's/\[X:s\]/[X:$tType]/'
reject undeclared input 's/q(t,X)/r(t,X)/'
reject wrong-arity input 's/q(t,X)/q(t,X,X)/'
reject shifted-type input 's/q(t,X)/q(s,X)/'
cp "$stage/proof.p.orig" "$stage/proof.p"
bounds() {
  cp "$stage/input.orig" "$stage/input"
  awk -v count="$1" -v depth="$2" 'BEGIN {
    printf "tff(extra,axiom,!["
    for (i=1;i<=count;i++) printf "%sX%d:s", (i==1 ? "" : ","), i
    printf "]: "
    for (i=1;i<=depth;i++) printf "~("
    printf "p(s,X%d)", count
    for (i=1;i<=depth;i++) printf ")"
    print ")."
  }' >>"$stage/input"
  check "bounds-$1-$2" "$3"
}
bounds 84 360 VerifiedGood
bounds 513 1 Unknown
bounds 2 513 Unknown
# A constructor annotation extends the depth of its enclosing formula.
annotation() {
  cp "$stage/input.orig" "$stage/input"
  awk -v neg="$1" -v ty="$2" 'BEGIN {
    print "tff(box_t,type,box:$tType>$tType)."
    printf "tff(extra,axiom,"
    for (i=0;i<neg;i++) printf "~("
    printf "![Z:"
    for (i=0;i<ty;i++) printf "box("
    printf "s"
    for (i=0;i<ty;i++) printf ")"
    printf "]: p(s,a)"
    for (i=0;i<neg;i++) printf ")"
    print ")."
  }' >>"$stage/input"
  check "annotation-$1-$2" "$3"
}
annotation 300 210 VerifiedGood
annotation 300 211 Unknown

# Shared declaration and axiom in distinct includes and in the local
# file. Local records still belong to one group across include directives.
sed -n '/^tff(p_t,/p; /^tff(shadow,/p' "$stage/input.orig" >"$stage/shared.ax"
cp "$stage/shared.ax" "$stage/other.ax"
{
  echo "include('shared.ax')."
  cat "$stage/input.orig"
  echo "include('other.ax')."
} >"$stage/input"
check repeated-local VerifiedGood
cat "$stage/shared.ax" >>"$stage/input"
check separated-local Unknown
{
  cat "$stage/input.orig"
  echo "include('shared.ax')."
  echo "include('other.ax')."
} >"$stage/input"
check repeated-library VerifiedGood
sed -n '/^tff(shadow,/p' "$stage/shared.ax" >>"$stage/other.ax"
check later-library-duplicate Unknown
# A change to a later copy must fail even when the first one was valid.
sed 's/\[X:t\]/[Y:t]/;s/q(t,X)/q(t,Y)/' "$stage/shared.ax" >"$stage/other.ax"
check changed-binder Unknown
if [[ $# -ge 2 ]]; then
  for name in ITP010_7 ITP021_7; do
    cp "$2/$name/input" "$stage/input"
    cp "$2/$name/proof.p" "$stage/proof.p"
    check "$name" VerifiedGood
    grep -Fq 'problem_unread=0' "$stage/$name.log"
  done
fi
echo 'strict TF1 lexical scope checks passed'
