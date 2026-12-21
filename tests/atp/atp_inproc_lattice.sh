#!/usr/bin/env bash
# The lattice search uses the two absorption laws, independent of symbol names.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/laws" <<'EOF'
cnf(left,axiom,v(X,u(Y,X))=X).
cnf(right,axiom,X=u(v(X,Y),X)).
EOF
cp "$tmp/laws" "$tmp/witness.p"
echo 'cnf(goal,negated_conjecture,v(a,u(b,c))!=u(v(a,b),v(a,c))).' >> "$tmp/witness.p"
cp "$tmp/laws" "$tmp/impossible.p"
echo 'cnf(extra,axiom,v(X,u(Y,Z))=u(v(X,Y),v(X,Z))).' >> "$tmp/impossible.p"
tail -1 "$tmp/witness.p" >> "$tmp/impossible.p"

for name in witness impossible; do
  "$solver" --ueq-lane=lattice --proof --wall=3 "$tmp/$name.p" > "$tmp/$name" 2> "$tmp/$name.trace"
done
grep -q '^% SZS status Satisfiable ' "$tmp/witness"
grep -q '^fmb lattice size 5 .*verified=1' "$tmp/witness.trace"
"$tmp/check" "$tmp/witness.p" "$tmp/witness"
if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/impossible"; then
  exit 1
fi
grep -q '^fmb lattice .*verified=0' "$tmp/impossible.trace"
if "$tmp/check" "$tmp/impossible.p" "$tmp/witness" > "$tmp/rejected" 2>&1; then
  exit 1
fi
grep -q 'violated extra' "$tmp/rejected"

# An identity separating H34 dual from H69 needs a larger witness than
# the small-order enumerator produces.
cp "$tmp/laws" "$tmp/large.p"
cat >> "$tmp/large.p" <<'EOF'
cnf(extra,axiom,u(X,v(Y,u(Z,U)))=u(X,v(Y,u(Z,v(Y,u(U,v(Y,Z))))))).
cnf(goal,negated_conjecture,v(a,u(b,c))!=u(v(a,u(c,v(a,b))),v(a,u(b,v(a,c))))).
EOF
"$solver" --ueq-lane=lattice --proof --wall=3 "$tmp/large.p" > "$tmp/large" 2> "$tmp/large.trace"
grep -q '^% SZS status Satisfiable ' "$tmp/large"
grep -q '^fmb lattice sat ' "$tmp/large.trace"
"$tmp/check" "$tmp/large.p" "$tmp/large"

# A failed or unsupported search leaves normal proof search intact.
"$cli" --schedule --wall=5 --szs --proof "$tmp/impossible.p" > "$tmp/proof" 2> "$tmp/log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 "$cli" --check --szs "$tmp/proof" | grep -q '^% SZS status VerifiedGood '

for name in LAT101-1 LAT122-1; do
  p="$here/data/inproc_fmb/$name.p"
  "$cli" --schedule --wall=15 --szs --proof "$p" > "$tmp/model" 2> "$tmp/log"
  grep -q '^% FindProof schedule winner: lattice$' "$tmp/log"
  "$tmp/check" "$p" "$tmp/model"
done
echo 'Lattice witness and fallback checks passed'
