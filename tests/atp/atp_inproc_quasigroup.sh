#!/usr/bin/env bash
# Products and divisions must work together on the original input records.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/div" <<'EOF'
cnf(left1,axiom,Y=back(X,t(X,Y))).
cnf(left2,axiom,t(X,back(X,Y))=Y).
cnf(right1,axiom,X=t(undo(X,Y),Y)).
cnf(right2,axiom,undo(t(X,Y),Y)=X).
EOF
cat > "$tmp/loop" <<'EOF'
cnf(id1,axiom,t(e,X)=X).
cnf(id2,axiom,X=t(X,e)).
EOF
cat "$tmp/div" > "$tmp/core.p"
cat >> "$tmp/core.p" <<'EOF'
cnf(ld,axiom,t(X,t(Y,Z))=t(t(X,Y),t(X,Z))).
cnf(goal,negated_conjecture,t(t(a,b),t(c,d))!=t(t(a,c),t(b,d))).
EOF
sed '/^cnf(left/d' "$tmp/core.p" > "$tmp/involution.p"
echo 'cnf(cancel,axiom,t(X,t(X,Y))=Y).' >> "$tmp/involution.p"
cat "$tmp/div" "$tmp/loop" > "$tmp/double.p"
cat >> "$tmp/double.p" <<'EOF'
cnf(moufang,axiom,t(t(X,Y),t(Z,X))=t(X,t(t(Y,Z),X))).
cnf(goal,negated_conjecture,t(t(a,b),c)!=t(a,t(b,c))).
EOF

check() {
  local name=$1
  "$solver" --ueq-lane=quasigroup --wall=3 --proof "$tmp/$name.p" > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Satisfiable ' "$tmp/$name.out"
  grep -q '^fmb quasigroup .*verified=1' "$tmp/$name.trace"
  "$tmp/check" "$tmp/$name.p" "$tmp/$name.out"
}
check core
check involution
check double
# The two directions of the trimedial implication are different.
# Check the actual interpretation even if a benchmark label disagrees.
cat "$tmp/div" > "$tmp/converse.p"
cat >> "$tmp/converse.p" <<'EOF'
cnf(aux,axiom,t(t(X,t(X,X)),t(Y,Z))=t(t(X,Y),t(t(X,X),Z))).
cnf(left,axiom,t(t(X,X),t(Y,Z))=t(t(X,Y),t(X,Z))).
cnf(goal,negated_conjecture,t(t(a,b),t(c,c))!=t(t(a,c),t(b,c))).
EOF
check converse
test "$(grep -c '^% SZS output start ' "$tmp/converse.out")" -eq 1
test "$(grep -c '^% SZS output end ' "$tmp/converse.out")" -eq 1
grep -q '^% SZS output start FiniteModel ' "$tmp/converse.out"
grep -q '^% SZS output end FiniteModel ' "$tmp/converse.out"
# Force a = b = c in the same model. The disequality must now fail.
sed -E '/^tff\([abc]_definition,/s/_[0-9]+/_1/' "$tmp/converse.out" > "$tmp/trivial"
test "$(grep -c "^tff([abc]_definition,.*_1')" "$tmp/trivial")" -eq 3
if "$tmp/check" "$tmp/converse.p" "$tmp/trivial" > "$tmp/failed" 2>&1; then
  exit 1
fi

# Commutative extensions, with an involution or with odd square roots.
for kind in binary odd; do
  cat "$tmp/div" "$tmp/loop" > "$tmp/$kind.p"
  echo 'cnf(commute,axiom,t(A,B)=t(B,A)).' >> "$tmp/$kind.p"
done
cat >> "$tmp/binary.p" <<'EOF'
cnf(involution,axiom,t(X,t(X,Y))=Y).
cnf(diagonal,axiom,t(X,X)=e).
EOF
cat >> "$tmp/odd.p" <<'EOF'
cnf(root,axiom,X=sq(t(X,X))).
cnf(square,axiom,t(sq(X),sq(X))=X).
EOF
for kind in binary odd; do
  echo 'cnf(goal,negated_conjecture,t(t(a,b),c)!=t(a,t(b,c))).' >> "$tmp/$kind.p"
  check "$kind"
  grep -q '^fmb extension ' "$tmp/$kind.trace"
done
# This identity includes both divisions and needs a nontrivial action
# on the kernel of the quotient map.
cat "$tmp/div" "$tmp/loop" > "$tmp/nuclear.p"
cat >> "$tmp/nuclear.p" <<'EOF'
cnf(cycle,axiom,back(A,t(t(A,B),C))=undo(t(B,t(C,A)),A)).
cnf(goal,negated_conjecture,t(t(t(a,a),b),c)!=t(t(a,a),t(b,c))).
EOF
check nuclear
grep -q '^fmb extension .*action=[1-9]' "$tmp/nuclear.trace"

# Remove the right division table without changing the product.
grep -v 'undo(' "$tmp/core.out" > "$tmp/incomplete"
if "$tmp/check" "$tmp/core.p" "$tmp/incomplete" > "$tmp/rejected" 2>&1; then
  exit 1
fi

cat "$tmp/div" "$tmp/loop" > "$tmp/impossible.p"
echo 'cnf(goal,negated_conjecture,back(a,t(a,b))!=b).' >> "$tmp/impossible.p"
sed 's/t(c,d)/other(c,d)/' "$tmp/core.p" > "$tmp/mixed.p"
for p in impossible mixed; do
  "$solver" --ueq-lane=quasigroup --proof --wall=0.25 "$tmp/$p.p" > "$tmp/out" 2> "$tmp/log"
  if grep -Eq '^% SZS status Satisfiable |FiniteModel' "$tmp/out"; then
    exit 1
  fi
done
"$cli" --schedule --wall=5 --szs --proof "$tmp/impossible.p" > "$tmp/proof" 2> "$tmp/log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 "$cli" --check --szs "$tmp/proof" | grep -q '^% SZS status VerifiedGood '
for n in 1 2; do
  "$cli" --cores="$n" --wall=5 --szs --proof "$tmp/core.p" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% FindProof schedule winner: quasigroup$' "$tmp/log"
  "$tmp/check" "$tmp/core.p" "$tmp/out"
done
echo 'Quasigroup model and fallback checks passed'
