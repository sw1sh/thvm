#!/usr/bin/env bash
set -euo pipefail
checker=${1:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  timeout 12 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -Eq "^% SZS status ($status) " "$tmp/$name.check"
  if [[ "$status" == VerifiedGood ]]; then
    grep -q ' skipped=0 ' "$tmp/$name.check"
  fi
}

# The first and last arguments must receive the same substitution.
for n in 16 17 61; do
  mid=$(awk -v n="$n" 'BEGIN {for (i=2;i<n;i++) printf ",c"}')
  for kind in resolve units; do
    suffix=' | p(X)'
    if [[ $kind == units ]]; then suffix=''; fi
    name="$kind$n"
    cat > "$tmp/$name.p" <<INPUT
cnf(left,axiom,w(X$mid,X)$suffix).
cnf(right,axiom,~w(a$mid,a)).
cnf(deny,axiom,~p(a)).
INPUT
    {
      echo "cnf(left,axiom,w(X$mid,X)$suffix,file('$name.p',left))."
      echo "cnf(right,axiom,~w(a$mid,a),file('$name.p',right))."
      if [[ $kind == units ]]; then
        echo 'cnf(done,plain,$false,inference(resolution,[status(thm)],[left,right])).'
      else
        echo "cnf(deny,axiom,~p(a),file('$name.p',deny))."
        echo 'cnf(derived,plain,p(a),inference(resolution,[status(thm)],[left,right])).'
        echo 'cnf(done,plain,$false,inference(resolution,[status(thm)],[derived,deny])).'
      fi
    } > "$tmp/$name.proof"
    check "$name" VerifiedGood
    if [[ $kind == resolve ]]; then
      sed 's/derived,plain,p(a)/derived,plain,p(b)/' "$tmp/$name.proof" > "$tmp/wrong$n.proof"
      check "wrong$n" 'Unknown|VerifiedBad'
    fi
    sed '/^cnf(right,/s/,a)/,b)/' "$tmp/$name.p" > "$tmp/changed"
    cp "$tmp/changed" "$tmp/$name.p"
    cp "$tmp/$name.proof" "$tmp/binding$name.proof"
    check "binding$name" 'Unknown|VerifiedBad'
    sed '/^cnf(right,/s/,a)/,b)/' "$tmp/$name.proof" > "$tmp/pivot$name.proof"
    check "pivot$name" 'Unknown|VerifiedBad'
    grep -q 'step=right .*verdict=VALID' "$tmp/pivot$name.check"
  done
done
echo 'strict wide predicates: ok'
