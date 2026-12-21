#!/usr/bin/env bash
# A single cited clause can be cheap to verify even when the universal
# matrix would distribute to exponentially many clauses.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout -k 2 14 "$checker" --check --szs "$PWD/proof.p" > log 2>&1
    grep -Eq "^% SZS status ($1) " log || { cat proof.p >&2; tail -15 log >&2; exit 1; }
  done
}

matrix='(p0(X) & q0(Y))'
clause='p0(A)'
for ((i=1; i<16; i++)); do
  matrix="$matrix | (p$i(X) & q$i(Y))"
  if ((i % 2)); then
    clause="q$i(B) | $clause"
  else
    clause="p$i(A) | $clause"
  fi
done
cat > input <<EOF
fof(big,axiom,(! [X,Y] : (($matrix) & (r(X) | s(X))))).
cnf(left,axiom,~r(a)).
cnf(right,axiom,~s(a)).
EOF
cat > base <<EOF
% SZS output start Proof for input
fof(b,axiom,(! [X,Y] : (($matrix) & (r(X) | s(X)))),file('input',big)).
cnf(l,axiom,~r(a),file('input',left)).
cnf(h,axiom,~s(a),file('input',right)).
cnf(large,plain,($clause),inference(cnf_transformation,[status(esa)],[b])).
cnf(small,plain,(s(A) | r(A)),inference(cnf_transformation,[status(esa)],[b])).
cnf(next,plain,(\$false | s(a)),inference(resolution,[status(thm)],[small,l])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[next,h])).
% SZS output end Proof for input
EOF
cp base proof.p
check VerifiedGood
for step in large small; do
  grep -q "step=$step .*why=clause of the distributed universal matrix" log
done
for edit in 's/p2(A)/p2(B)/' 's/p2(A) | //' 's/p2(A)/p0(A)/' \
  's/s(A) | r(A)/s(A) | r(B)/' 's/false | s(a)/false | r(a)/'; do
  sed "$edit" base > proof.p
  ! cmp -s base proof.p || exit 1
  check 'Unknown|VerifiedBad'
done
echo 'Directed distribution and false disjunct checks passed'
