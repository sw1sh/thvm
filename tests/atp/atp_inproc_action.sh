#!/usr/bin/env bash
# The tables are reconstructed and each source equation checked independently.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/laws" <<'EOF'
cnf(distribute,axiom,h(h(Z,X),h(Z,Y))=h(Z,h(X,Y))).
cnf(diagonal,axiom,Y=h(Y,Y)).
EOF
cat "$tmp/laws" > "$tmp/left.p"
echo 'cnf(goal,negated_conjecture,h(h(h(b,a),a),h(b,c))!=h(h(b,a),h(h(a,b),c))).' >> "$tmp/left.p"
cat > "$tmp/right.p" <<'EOF'
cnf(goal,negated_conjecture,t(t(c,b),t(a,t(a,b)))!=t(t(c,t(b,a)),t(a,b))).
cnf(diagonal,axiom,t(P,P)=P).
cnf(distribute,axiom,t(t(X,Y),Z)=t(t(X,Z),t(Y,Z))).
EOF
for side in left right; do
  "$solver" --ueq-lane=action --proof --wall=3 "$tmp/$side.p" > "$tmp/$side" 2> "$tmp/log"
  grep -q '^% SZS status Satisfiable ' "$tmp/$side"
  grep -q '^fmb action .*verified=1' "$tmp/log"
  "$tmp/check" "$tmp/$side.p" "$tmp/$side"
  cp "$tmp/log" "$tmp/$side.trace"
done
# Small transitive affine bases should reach a separating extension
# directly, before general (possibly nontransitive) base enumeration.
grep -q '^fmb action .*affine=1 ' "$tmp/left.trace"

# Splitting a point of an affine base can separate terms whose images
# under the quotient are equal. Keep the four-variable axiom active.
cat "$tmp/laws" > "$tmp/split.p"
cat >> "$tmp/split.p" <<'EOF'
cnf(extra,axiom,h(h(h(X,Y),h(Z,X)),h(h(h(X,Y),h(X,Z)),h(h(Z,X),W)))=h(h(h(X,Y),h(h(Z,X),X)),h(h(h(X,Y),Z),h(h(Z,X),W)))).
cnf(separate,negated_conjecture,h(h(h(b,h(a,b)),h(a,b)),h(h(b,h(b,a)),c))!=h(h(h(b,h(a,b)),h(h(a,b),b)),h(h(b,a),c))).
EOF
"$cli" --schedule --wall=5 --szs --proof "$tmp/split.p" > "$tmp/out" 2> "$tmp/log"
grep -q '^% FindProof schedule winner: action$' "$tmp/log"
grep -q '^fmb action .*verified=1' "$tmp/log"
"$tmp/check" "$tmp/split.p" "$tmp/out"

# A third point acts on a closed base. A cyclic action alone cannot
# distinguish the two rightmost arguments in this pair of identities.
cat "$tmp/laws" > "$tmp/mutual.p"
cat >> "$tmp/mutual.p" <<'EOF'
cnf(extra,axiom,h(h(X,h(Y,X)),h(h(Y,h(X,Y)),h(h(Z,Y),X)))=h(h(h(X,h(Y,X)),Y),h(X,h(h(Z,Y),X)))).
cnf(separate,negated_conjecture,h(h(a,h(b,a)),h(h(b,h(a,b)),h(c,a)))!=h(h(h(a,h(b,a)),b),h(a,h(c,a)))).
EOF
"$cli" --schedule --wall=5 --szs --proof "$tmp/mutual.p" > "$tmp/out" 2> "$tmp/log"
grep -q '^% FindProof schedule winner: action$' "$tmp/log"
grep -q '^fmb action .*verified=1' "$tmp/log"
"$tmp/check" "$tmp/mutual.p" "$tmp/out"

# Commutativity is not implicit. Equality of the two argument orders
# must be tested as an extra law, including on the extension.
cat "$tmp/laws" > "$tmp/ordered.p"
echo 'cnf(order,negated_conjecture,h(a,b)!=h(b,a)).' >> "$tmp/ordered.p"
"$solver" --ueq-lane=action --proof --wall=3 "$tmp/ordered.p" > "$tmp/witness" 2> "$tmp/log"
"$tmp/check" "$tmp/ordered.p" "$tmp/witness"
echo 'cnf(symmetry,axiom,h(X,Y)=h(Y,X)).' > "$tmp/impossible.p"
cat "$tmp/ordered.p" >> "$tmp/impossible.p"
if "$tmp/check" "$tmp/impossible.p" "$tmp/witness" > "$tmp/rejected" 2>&1; then
  exit 1
fi
grep -q 'violated symmetry' "$tmp/rejected"
sed 's/h(b,c)/g(b,c)/' "$tmp/left.p" > "$tmp/mixed.p"
sed 's/h(Z,h(X,Y))/h(Z,h(Y,X))/' "$tmp/left.p" > "$tmp/other.p"
for p in impossible mixed other; do
  "$solver" --ueq-lane=action --proof --wall=0.3 "$tmp/$p.p" > "$tmp/out" 2> "$tmp/log"
  if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/out"; then
    exit 1
  fi
done
for n in 1 2; do
  "$cli" --cores="$n" --wall=5 --szs --proof "$tmp/left.p" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% FindProof schedule winner: action$' "$tmp/log"
  "$tmp/check" "$tmp/left.p" "$tmp/out"
done
"$cli" --schedule --wall=5 --szs --proof "$tmp/impossible.p" > "$tmp/proof" 2> "$tmp/log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 "$cli" --check --szs "$tmp/proof" | grep -q '^% SZS status VerifiedGood '
echo 'Self-distributive action and fallback checks passed'
