#!/usr/bin/env bash
# A formula label is the entire atom, including the suffix beyond PC_NAME.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=3 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 12 "$checker" --check --szs proof > status 2> log
    grep -Eq "^% SZS status ($1) " status || { tail -10 log; cat status; exit 1; }
  done
}
original() {
  printf '%s(%s,axiom,p(a)).\ncnf(other,axiom,~p(a)).\n' "$kind" "$1" > input
}
cite() {
  cat > proof <<PROOF
$kind(u,axiom,p(a),file('input',$1 )).
cnf(v,axiom,~p(a),file('input',other)).
cnf(end,plain,\$false,inference(resolution,[status(thm)],[u,v])).
PROOF
}

prefix=$(printf 'x%0190d' 0)
limit=$(printf 'x%04095d' 0)
for kind in cnf fof; do
  for name in "$prefix" "${prefix}x" "$limit" "'$prefix, has \'quotes\' and \\\\ slash '"; do
    original "$name"
    cite "$name"
    check VerifiedGood
    cite "${prefix}z"
    check 'Unknown|VerifiedBad'
  done

  # Put a decoy with the same prefix first. Only the exact name can supply p(a).
  original "${prefix}b"
  sed -i "1i$kind(${prefix}a,axiom,q(a))." input
  cite "${prefix}b"
  check VerifiedGood
  cite "'${prefix}b'"
  check VerifiedGood
  for name in "$prefix" "${prefix}a" "${prefix}c" "'$prefix\qb'" "\"${prefix}b\"" "${prefix}b:detail"; do
    cite "$name"
    check 'Unknown|VerifiedBad'
  done
  original "$prefix"
  cite "${prefix}x"
  check 'Unknown|VerifiedBad'
  original "${limit}x"
  cite "${limit}x"
  check 'Unknown|VerifiedBad'
done
echo 'Full file labels at 191, 192, 4096 and 4097 bytes, escapes and prefix collisions passed'
