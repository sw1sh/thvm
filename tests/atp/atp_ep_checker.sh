#!/usr/bin/env bash
set -euo pipefail
checker=${1:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_WALL=8
printf 'cnf(neg,axiom,a != a).\n' > "$tmp/original.p"
{
  printf "cnf(src,axiom,a != a,file('%s',neg)).\n" "$tmp/original.p"
  cat <<'PROOF'
fof(def,definition,(![X,Y]:(proxy(X,Y) <=> X=Y)),introduced(definition,[new_symbols(naming,[proxy])])).
cnf(neg,plain,~proxy(a,a),inference(equality_proxy_replacement,[status(thm)],[src,def])).
cnf(reflexive,plain,proxy(X,X),inference(equality_proxy_axiom,[status(thm)],[def])).
cnf(symmetric,plain,proxy(Y,X) | ~proxy(X,Y),inference(equality_proxy_axiom,[status(thm)],[def])).
cnf(transitive,plain,~proxy(B,C) | proxy(A,C) | ~proxy(A,B),inference(equality_proxy_axiom,[status(thm)],[def])).
cnf(copy,plain,proxy(X,X),inference(copied,[status(thm)],[reflexive])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[copy,neg])).
PROOF
} > "$tmp/ok.proof"

check() {
  local name=$1 expected=$2 atp=$3
  THVM_PROOFCHECK_ATP="$atp" timeout 12 "$checker" --check --szs "$tmp/$name.proof" \
    > "$tmp/$name.check" 2>&1
  grep -q "^% SZS status $expected " "$tmp/$name.check"
}

check ok VerifiedGood 0
sed 's/inference(copied,/inference(equality_proxy_axiom,/' "$tmp/ok.proof" > "$tmp/wrong-parent.proof"
sed '/cnf(done/i\
cnf(unattributed,plain,a=a,inference(equality_proxy_axiom,[status(thm)],[])).
' "$tmp/ok.proof" > "$tmp/unattributed.proof"
sed 's/| proxy(A,C) |/| proxy(B,A) |/' "$tmp/ok.proof" > "$tmp/wrong-endpoints.proof"
for name in wrong-parent unattributed wrong-endpoints; do
  check "$name" Unknown 0
  check "$name" Unknown 1
done

# A clause may hold an equation the other way round than its proxy.
printf 'cnf(ne,axiom,f(X) != a | p(X)).\ncnf(eq,axiom,f(b) = a).\ncnf(np,axiom,~p(b)).\n' > "$tmp/turned.p"
{
  sed -n "s|^cnf(\([a-z]*\),axiom,\(.*\))\.$|cnf(\1,axiom,\2,file('$tmp/turned.p',\1)).|p" "$tmp/turned.p"
  cat <<'PROOF'
fof(def,definition,(![X,Y]:(proxy(X,Y) <=> X=Y)),introduced(definition,[new_symbols(naming,[proxy])])).
cnf(neg,plain,~proxy(a,f(Z)) | p(Z),inference(equality_proxy_replacement,[status(thm)],[ne,def])).
cnf(pos,plain,proxy(a,f(b)),inference(equality_proxy_replacement,[status(thm)],[eq,def])).
cnf(res,plain,p(b),inference(resolution,[status(thm)],[neg,pos])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[res,np])).
PROOF
} > "$tmp/turned.proof"
check turned VerifiedGood 0
sed '/^cnf(neg/s/proxy(a,f(Z))/proxy(a,f(b))/' "$tmp/turned.proof" > "$tmp/turned-bound.proof"
sed '/^cnf(pos/s/proxy(a,f(b))/proxy(a,b)/' "$tmp/turned.proof" > "$tmp/turned-side.proof"
sed '/^cnf(neg/s/~proxy/proxy/' "$tmp/turned.proof" > "$tmp/turned-sign.proof"
for name in turned-bound turned-side turned-sign; do
  check "$name" '\(Unknown\|VerifiedBad\)' 0
done

echo 'strict equality proxy axioms: ok'
