#!/usr/bin/env bash
# Strict erased TF1 replay. The optional second argument contains original
# input/proof.p pairs for LCL789_5 and SCT229_5.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  local name=$1 want=$2
  (cd "$stage" && "$checker" --check --szs proof.p) >"$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $want for proof.p" "$stage/$name.log"; then
    echo "$name failed" >&2
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
  if [[ $want == VerifiedGood ]]; then
    grep -q '^PCDBG erased TF1 checked inputs=' "$stage/$name.log"
    grep -Fxq "PCDBG erased TFF verified: $3 records" "$stage/$name.log"
  fi
}
reject() {
  local name=$1 file=$2 script=$3
  cp "$stage/input.orig" "$stage/input"
  cp "$stage/proof.p.orig" "$stage/proof.p"
  sed -e "$script" "$stage/$file.orig" >"$stage/$file"
  if cmp -s "$stage/$file.orig" "$stage/$file"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
}
baseline() {
  cp "$stage/input" "$stage/input.orig"
  cp "$stage/proof.p" "$stage/proof.p.orig"
  check "$1" VerifiedGood "$2"
}
cat >"$stage/input" <<'IN'
tff(ty,type,s:$tType).
tff(ty2,type,t:$tType).
tff(box_t,type,box:$tType>$tType).
tff(x_t,type,x:box(s)).
tff(y_t,type,y:box(s)).
tff(p_t,type,p: !>[A:$tType] : (A > $o)).
tff(q_t,type,q: !>[A:$tType] : (A > $o)).
tff(unused,axiom,![A:$tType,X:A] : (q(A,X) => p(A,X))).
tff(seed,axiom,p(box(s),x)).
tff(goal,conjecture,p(box(s),x)).
IN
cat >"$stage/proof.p" <<'PROOF'
% SZS output start Proof for input
fof(f1, axiom, p(box_(s_),x), file('input',seed)).
fof(n1, plain, p(box_(s_),x), inference(nnf_transformation,[status(thm)],[f1])).
cnf(c1, plain, p(box_(s_),x), inference(cnf_transformation,[status(esa)],[n1])).
fof(f2, conjecture, p(box_(s_),x), file('input',goal)).
fof(g2, negated_conjecture, ~(p(box_(s_),x)), inference(negated_conjecture,[status(cth)],[f2])).
fof(n2, plain, ~p(box_(s_),x), inference(nnf_transformation,[status(thm)],[g2])).
cnf(c2, plain, ~p(box_(s_),x), inference(cnf_transformation,[status(esa)],[n2])).
cnf(end, plain, $false, inference(resolution,[status(thm)],[c1,c2])).
% SZS output end Proof for input
PROOF
baseline ground 8
reject changed-axiom input '/^tff(seed,/s/,x)/,y)/'
reject changed-goal input '/^tff(goal,/s/,x)/,y)/'
reject mistyped input '/^tff(x_t,/s/box(s)/box(t)/'
reject missing-declaration input '/^tff(p_t,/d'
reject bad-constructor input '/^tff(box_t,/s/\$tType>//'
reject altered-signature input '/^tff(p_t,/s/(A >/(s >/'
reject ill-typed-uncited input '/^tff(unused,/s/q(A,X)/q(t,X)/'
reject duplicate-name input '/^tff(unused,/s/unused/seed/'
reject duplicate-variable input '/^tff(unused,/s/,X:A/,X:A,X:A/'
reject free-variable input '/^tff(unused,/s/p(A,X)/p(A,Y)/'
reject shifted-name input '/^tff(y_t,/s/y:box/box_:box/'
reject fake-source proof.p '/^fof(f1,/s/,seed)/,unused)/'
reject swapped-source proof.p '/^fof(f1,/s/,seed)/,goal)/'
reject wrong-role proof.p '/^fof(f1,/s/axiom/conjecture/'
reject false-predicate proof.p 's/p(box_/q(box_/g'
reject wrong-type-term proof.p 's/box_(s_)/box_(t)/g'
reject wrong-binding proof.p 's/,x)/,y)/g'
reject wrong-parent proof.p '/^cnf(end,/s/c1,c2/c1,c1/'
reject unsupported-rule proof.p '/^cnf(end,/s/resolution/mystery/'
reject spurious-theory proof.p '/^cnf(end,/s/resolution/arithmetic_lemma/'
reject positive-conjecture proof.p '/^cnf(end,/s/c1,c2/f2,c2/'
# An uncited long record survives intact. A lossy proof citation can
# never be matched to a shorter prefix in the original.
prefix=$(printf 'r%0190d' 0)
sed -e "s/tff(unused,/tff(${prefix}tail,/" -e "s/tff(seed,/tff($prefix,/" "$stage/input.orig" > "$stage/input"
sed "s/,seed)/,$prefix)/" "$stage/proof.p.orig" > "$stage/proof.p"
baseline long-uncited 8
reject long-citation proof.p "/^fof(f1,/s/,$prefix)/,${prefix}tail)/"
reject long-prefix input "s/tff($prefix,/tff(${prefix}tail2,/"
reject long-duplicate input "s/tff($prefix,/tff(${prefix}tail,/"
# A full citation must select the correct one of two long names,
# including its suffix, and an exact role must match the source.
sed -e "s/tff($prefix,axiom,/tff(${prefix}leaf,hypothesis,/" "$stage/input.orig" > "$stage/input"
sed -e "/^fof(f1,/s/axiom/hypothesis/" -e "s/,$prefix)/,${prefix}leaf)/" "$stage/proof.p.orig" > "$stage/proof.p"
baseline long-hypothesis 8
reject wrong-hypothesis-name proof.p "s/${prefix}leaf/${prefix}tail/"
reject short-hypothesis-name proof.p "s/${prefix}leaf/$prefix/"
reject longer-hypothesis-name proof.p "s/${prefix}leaf/${prefix}leafx/"
reject malformed-name proof.p "s/${prefix}leaf/${prefix}leaf()/"
reject name-with-details proof.p "s/${prefix}leaf/${prefix}leaf:detail/"
reject unknown-role proof.p '/^fof(f1,/s/hypothesis/other/'
reject different-role proof.p '/^fof(f1,/s/hypothesis/axiom/'
reject wrong-original-role input '/hypothesis/s/hypothesis/axiom/'
reject citation-info proof.p '/^fof(f1,/s/))\.$/),[])./'
# A fixed point for k(T) must use its result type box(T). The input
# supplies only a tagged equation. The closing proof uses the fixed
# point in a superposition with that equation.
cat >"$stage/input" <<'IN'
tff(ty,type,s:$tType).
tff(box_t,type,box:$tType>$tType).
tff(x_t,type,x:box(s)).
tff(p_t,type,p: !>[A:$tType] : (A > $o)).
tff(k_t,type,k: !>[A:$tType] : box(A)).
tff(unused,axiom,p(box(s),x)).
tff(all_x,axiom,![X:box(s)] : (X=x)).
tff(goal,conjecture,k(s)=x).
IN
cat >"$stage/proof.p" <<'PROOF'
% SZS output start Proof for input
fof(f1, axiom, ![X] : (tag(box_(s_),X)=x), file('input',all_x)).
fof(n1, plain, ![X] : (tag(box_(s_),X)=x), inference(nnf_transformation,[status(thm)],[f1])).
cnf(c1, plain, tag(box_(s_),X)=x, inference(cnf_transformation,[status(esa)],[n1])).
fof(ft, axiom, ![T] : (tag(box_(T),k(T))=k(T)), introduced(definition,[new_symbols(definition,[tag])])).
fof(nt, plain, ![T] : (tag(box_(T),k(T))=k(T)), inference(nnf_transformation,[status(thm)],[ft])).
cnf(ct, plain, tag(box_(T),k(T))=k(T), inference(cnf_transformation,[status(esa)],[nt])).
fof(f2, conjecture, k(s_)=x, file('input',goal)).
fof(g2, negated_conjecture, ~(k(s_)=x), inference(negated_conjecture,[status(cth)],[f2])).
fof(n2, plain, k(s_)!=x, inference(nnf_transformation,[status(thm)],[g2])).
cnf(c2, plain, k(s_)!=x, inference(cnf_transformation,[status(esa)],[n2])).
cnf(r, plain, k(s_)=x, inference(superposition,[status(thm)],[ct,c1])).
cnf(e, plain, x!=x, inference(demodulation,[status(thm)],[r,c2])).
cnf(end, plain, $false, inference(equality_resolution,[status(thm)],[e])).
% SZS output end Proof for input
PROOF
baseline tagged 13
reject wrong-result proof.p 's/box_(T)/T/g'
reject specialized-result proof.p 's/box_(T)/box_(s_)/g'
reject wrong-tag-witness proof.p '/^fof(ft,/s/\[tag\]/[box_]/'
reject wrong-tag-body proof.p '/^fof(ft,/s/=k(T)/=x/'
reject wrong-tag-argument proof.p '/^fof(ft,/s/k(T)/k(s_)/g'
reject wrong-tag-role proof.p '/^fof(ft,/s/axiom/plain/'
reject fake-tag-file proof.p '/^fof(ft,/s/introduced(.*$/file(input,all_x))./'
reject missing-tag proof.p '/^fof(ft,/d'
reject forged-guard proof.p '/^fof(f1,/s/tag(box_(s_),X)/X/'
reject shadow-tag input '/^tff(ty,/i\
tff(tagt,type,tag:s).
'
if [[ -n ${2:-} ]]; then
  cp "$2/LCL789_5/"{input,proof.p} "$stage/"
  baseline lcl789 13
  reject lcl-type proof.p 's/type_/bool_/g'
  reject lcl-origin input '/^    t2 = aa(/s/= aa/!= aa/'
  cp "$2/SCT229_5/"{input,proof.p} "$stage/"
  baseline sct229 10
  reject sct-axiom input '/^    a != b ).$/s/!=/=/'
  reject sct-goal input '/^    b != a ).$/s/!=/=/'
  reject sct-parent proof.p '/^cnf(p320,/s/c293, c2/c293, c293/'
fi
echo 'strict erased TF1 replay passed'
