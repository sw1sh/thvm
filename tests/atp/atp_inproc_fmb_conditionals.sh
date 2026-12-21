#!/usr/bin/env bash
# Conditionals are recognized by their equations, including reversed ones.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_LANE=fmb THVM_ATP_RSS_ABORT_MB=1400
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/nested.p" <<'EOF'
cnf(left,axiom,pick(X,X,Y,Z)=Y).
cnf(right,axiom,B=when(A,A,B,C)).
cnf(marked,axiom,mark(c)=yes).
cnf(guard,axiom,yes=pick(mark(X),yes,when(a,b,done(X),yes),yes)).
cnf(deny,negated_conjecture,done(c)!=yes).
EOF
cp "$tmp/nested.p" "$tmp/refuted.p"
echo 'cnf(force,axiom,a=b).' >> "$tmp/refuted.p"
cat > "$tmp/extra.p" <<'EOF'
cnf(left,axiom,pick(X,X,Y,Z)=Y).
cnf(other,axiom,pick(a,b,a,b)=a).
cnf(deny,negated_conjecture,a!=b).
EOF
cat > "$tmp/limited.p" <<'EOF'
cnf(partial,axiom,pick(X,X,Y,Y)=Y).
cnf(other,axiom,pick(a,a,b,c)=c).
cnf(deny,negated_conjecture,b!=c).
EOF

for name in nested refuted extra limited; do
  "$solver" --proof --wall=2 "$tmp/$name.p" > "$tmp/$name.out" 2> "$tmp/$name.log"
done
for name in nested refuted; do
  grep -q '^fmb conditionals 2 guards 2$' "$tmp/$name.log"
done
for name in extra limited; do
  if grep -q '^fmb conditionals ' "$tmp/$name.log"; then
    exit 1
  fi
done
for name in nested extra limited; do
  grep -q '^% SZS status Satisfiable ' "$tmp/$name.out"
  "$tmp/check" "$tmp/$name.p" "$tmp/$name.out"
done
if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/refuted.out"; then
  exit 1
fi
echo 'Conditional projection and fallback checks passed'
