#!/usr/bin/env bash
# Every eliminated operation must be restored in the original signature.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_LANE=fmb THVM_ATP_RSS_ABORT_MB=1400
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/defs.p" <<'EOF'
cnf(outer,axiom,wrap(X,Y)=flip(f(Y),X)).
cnf(inner,axiom,pair(V,f(U))=flip(U,V)).
cnf(extra,axiom,unused(X)=pair(X,X)).
cnf(project,axiom,pair(X,Y)=X).
cnf(identity,axiom,f(X)=X).
cnf(deny,negated_conjecture,wrap(a,b)!=b).
EOF
sed 's/wrap(a,b)!=b/wrap(a,b)!=a/' "$tmp/defs.p" > "$tmp/refuted.p"
cat > "$tmp/cycle.p" <<'EOF'
cnf(one,axiom,p(X)=r(r(X))).
cnf(two,axiom,r(Y)=p(p(Y))).
cnf(deny,negated_conjecture,p(a)!=p(b)).
EOF

# This compact chain expands to a right side above the preprocessing cap.
cat > "$tmp/large.p" <<'EOF'
cnf(p1,axiom,d1(X)=pair(X,X)).
cnf(p2,axiom,d2(X)=d1(d1(X))).
cnf(p3,axiom,d3(X)=d2(d2(X))).
cnf(p4,axiom,d4(X)=d3(d3(X))).
cnf(project,axiom,pair(X,Y)=X).
cnf(deny,negated_conjecture,d4(a)!=b).
EOF

for name in defs refuted cycle large; do
  "$solver" --proof --wall=2 "$tmp/$name.p" > "$tmp/$name.out" 2> "$tmp/$name.log"
done
for name in defs refuted; do
  grep -q '^fmb eliminated 3 functions$' "$tmp/$name.log"
done
grep -q '^fmb eliminated 1 functions$' "$tmp/cycle.log"
if grep -q '^fmb eliminated ' "$tmp/large.log"; then
  exit 1
fi
for name in defs cycle large; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$name.out"
  "$tmp/check" "$tmp/$name.p" "$tmp/$name.out"
done
if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/refuted.out"; then
  exit 1
fi
echo 'Eliminated function reconstruction checks passed'
