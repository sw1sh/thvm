#!/usr/bin/env bash
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout -k 2 15 "$checker" --check --szs proof > status 2> log
  grep -Eq "^% SZS status ($1) " status || { tail -7 log >&2; cat status >&2; exit 1; }
}
cat > input <<'EOF'
cnf(denial,negated_conjecture,$false).
EOF
"$checker" --schedule --cores=1 --szs --wall=5 --proof input > proof
grep -q '^% SZS status Unsatisfiable ' proof
grep -q 'cnf_transformation' proof
check VerifiedGood
cp proof good
sed 's/nnf_transformation/another_rule/' good > proof
check 'Unknown|VerifiedBad'
sed '/cnf_transformation/s/status(esa)/status(cth)/' good > proof
check 'Unknown|VerifiedBad'
sed '/nnf_transformation/s/\$false/\$true/' good > proof
check 'Unknown|VerifiedBad'
cp good proof
echo 'cnf(denial,negated_conjecture,p(a)).' > input
check 'Unknown|VerifiedBad'
echo 'Native empty input clause and rejection checks passed'
