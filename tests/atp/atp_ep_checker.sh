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

echo 'strict equality proxy axioms: ok'
