#!/usr/bin/env bash
# Ground definitions are shared across equations and private to the encoding.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_LANE=fmb THVM_ATP_RSS_ABORT_MB=1400
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/shared.p" <<'EOF'
cnf(eq1,axiom,f(g(a),g(a))=fmbdef0).
cnf(eq2,axiom,h(X)=g(a)).
cnf(neq,negated_conjecture,g(a)!=fmbdef0).
EOF
cat > "$tmp/ordered.p" <<'EOF'
cnf(neq,negated_conjecture,f(a,b)!=f(b,a)).
EOF
cat > "$tmp/refuted.p" <<'EOF'
cnf(eq,axiom,f(X,X)=X).
cnf(neq,negated_conjecture,f(g(a),g(a))!=g(a)).
EOF

for name in shared ordered refuted; do
  "$solver" --proof --wall=2 "$tmp/$name.p" > "$tmp/$name.out" 2> "$tmp/$name.log"
  grep -q '^fmb ground definitions 2$' "$tmp/$name.log"
done
for name in shared ordered; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$name.out"
  "$tmp/check" "$tmp/$name.p" "$tmp/$name.out"
done
if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/refuted.out"; then
  exit 1
fi
echo 'Ground definition checks passed'
