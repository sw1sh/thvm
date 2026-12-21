#!/usr/bin/env bash
# Interpret complements, both bounds and all binary entries independently.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/laws" <<'EOF'
cnf(absorb1,axiom,X=u(v(Y,X),X)).
cnf(absorb2,axiom,v(X,u(X,Y))=X).
cnf(involution,axiom,X=r(r(X))).
cnf(upper,axiom,hi=u(X,r(X))).
cnf(lower,axiom,v(r(X),X)=lo).
cnf(reverse,axiom,r(v(X,Y))=u(r(X),r(Y))).
cnf(reverse2,axiom,v(r(X),r(Y))=r(u(X,Y))).
EOF
cat "$tmp/laws" > "$tmp/simple.p"
echo 'cnf(goal,negated_conjecture,v(a,u(b,r(a)))!=v(a,b)).' >> "$tmp/simple.p"
cat "$tmp/laws" > "$tmp/weak.p"
cat >> "$tmp/weak.p" <<'EOF'
cnf(extra,axiom,u(v(r(X),u(X,Y)),u(r(Y),v(X,Y)))=hi).
cnf(goal,negated_conjecture,v(a,u(b,v(a,u(r(a),v(a,b)))))!=v(a,u(r(a),v(a,b)))).
EOF
cat "$tmp/laws" > "$tmp/false.p"
echo 'cnf(goal,negated_conjecture,r(u(a,b))!=v(r(a),r(b))).' >> "$tmp/false.p"

for p in simple weak; do
  "$solver" --ueq-lane=lattice --proof --wall=5 "$tmp/$p.p" > "$tmp/$p.out" 2> "$tmp/log"
  grep -q '^% SZS status Satisfiable ' "$tmp/$p.out"
  grep -q '^fmb ortholattice .*verified=1' "$tmp/log"
  "$tmp/check" "$tmp/$p.p" "$tmp/$p.out"
done
# Verify both published bounds and check a damaged complement table.
grep -v 'r(' "$tmp/weak.out" > "$tmp/missing"
if "$tmp/check" "$tmp/weak.p" "$tmp/missing" > "$tmp/missing.log" 2>&1; then
  exit 1
fi
"$cli" --cores=2 --wall=5 --proof --szs "$tmp/simple.p" > "$tmp/parallel" 2> "$tmp/log"
grep -q '^% FindProof schedule winner: lattice$' "$tmp/log"
"$tmp/check" "$tmp/simple.p" "$tmp/parallel"
if "$tmp/check" "$tmp/false.p" "$tmp/simple.out" > "$tmp/reject" 2>&1; then
  exit 1
fi
grep -q 'violated goal' "$tmp/reject"
"$solver" --ueq-lane=lattice --wall=0.25 --proof "$tmp/false.p" > "$tmp/out" 2> "$tmp/log"
if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/out"; then
  exit 1
fi
"$cli" --schedule --wall=5 --proof --szs "$tmp/false.p" > "$tmp/proof" 2> "$tmp/log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 "$cli" --check --szs "$tmp/proof" | grep -q '^% SZS status VerifiedGood '
echo 'Orthocomplement and dual lattice checks passed'
