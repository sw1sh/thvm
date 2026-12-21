#!/usr/bin/env bash
# The order solver must produce ordinary, grounded, independently checked steps.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

cat > "$tmp/basis" <<'END'
cnf(im,axiom,m(X,X)=X).
cnf(ij,axiom,j(X,X)=X).
cnf(bm,axiom,m(X,j(X,Y))=X).
cnf(bj,axiom,j(X,m(X,Y))=X).
cnf(cm,axiom,m(X,Y)=m(Y,X)).
cnf(cj,axiom,j(X,Y)=j(Y,X)).
cnf(am,axiom,m(m(X,Y),Z)=m(X,m(Y,Z))).
cnf(aj,axiom,j(j(X,Y),Z)=j(X,j(Y,Z))).
END

prove_order() {
  timeout 15 "$solver" --proof --wall=5 --ueq-lane=lattice-order "$tmp/input" > "$tmp/proof" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
  grep -Eq '^tptp lane lattice-order .* r=1' "$tmp/log"
  test "$(grep -c '^% SZS output start ' "$tmp/proof")" -eq 1
  test "$(grep -c '^% SZS output end ' "$tmp/proof")" -eq 1
  grep -Fxq '% SZS output start Proof for input' "$tmp/proof"
  grep -Fxq '% SZS output end Proof for input' "$tmp/proof"
  grep -q 'inference(rw,' "$tmp/proof"
  timeout 15 "$cli" --check --szs "$tmp/proof" > "$tmp/replay" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
}

reject_order() {
  timeout 15 "$solver" --proof --wall=5 --ueq-lane=lattice-order "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
  grep -q '^% SZS status GaveUp ' "$tmp/out"
  ! grep -q 'SZS output start' "$tmp/out"
}

# Free lattice, both directions, including constant and operation renaming.
cat "$tmp/basis" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(j(a,b),j(a,m(a,b)))!=a).' >> "$tmp/input"
prove_order
sed 's/m(/cap(/g;s/j(/cup(/g;s/\([^,]*,[^,]*,\)\([^=]*\)=\(.*\))\./\1\3=\2)./' "$tmp/basis" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,cup(cap(b,a),cap(a,cup(b,a)))!=a).' >> "$tmp/input"
prove_order

# Distributivity is independent of the lattice laws. Its dual follows
# once an appropriate extra law is available.
echo 'cnf(goal,negated_conjecture,j(a,m(b,c))!=m(j(a,b),j(a,c))).' > "$tmp/goal"
cat "$tmp/basis" "$tmp/goal" > "$tmp/input"
reject_order
echo 'cnf(d,axiom,m(X,j(Y,Z))=j(m(X,Y),m(X,Z))).' > "$tmp/d"
cat "$tmp/basis" "$tmp/d" "$tmp/goal" > "$tmp/input"
prove_order
grep -q 'inference(instantiate,' "$tmp/proof"
timeout 15 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/default" 2> "$tmp/log"
cmp "$tmp/proof" "$tmp/default"
timeout 15 "$cli" --schedule --szs --proof --wall=5 "$tmp/input" > "$tmp/cli" 2> "$tmp/log"
test "$(grep -c '^% SZS output start ' "$tmp/cli")" -eq 1
test "$(grep -c '^% SZS output end ' "$tmp/cli")" -eq 1
grep -Fxq "% SZS output start Proof for $tmp/input" "$tmp/cli"
grep -Fxq "% SZS output end Proof for $tmp/input" "$tmp/cli"
timeout 15 "$cli" --check --szs "$tmp/cli" > "$tmp/cli.check" 2>&1
grep -q '^% SZS status VerifiedGood ' "$tmp/cli.check"
for law in im ij 'i[mj]'; do
  grep -v "^cnf($law," "$tmp/basis" > "$tmp/input"
  cat "$tmp/d" "$tmp/goal" >> "$tmp/input"
  prove_order
done
for law in bm bj cm cj am aj; do
  grep -v "^cnf($law," "$tmp/basis" > "$tmp/input"
  cat "$tmp/d" "$tmp/goal" >> "$tmp/input"
  reject_order
done
cat "$tmp/basis" "$tmp/d" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(a,b)!=j(a,b)).' >> "$tmp/input"
reject_order
echo 'Free and extended lattice order proof, replay and refusal passed'

# A second substitution needs an inequality at the dual of a goal
# endpoint. The dual term does not appear on either side of the goal.
cat "$tmp/basis" > "$tmp/input"
cat >> "$tmp/input" <<'END'
cnf(h,axiom,j(X,m(Y,j(Z,m(Y,W))))=j(X,m(Y,j(Z,m(W,j(X,Y)))))).
cnf(goal,negated_conjecture,m(a,j(b,m(c,j(a,d))))!=m(a,j(b,m(c,j(d,m(c,j(a,b))))))).
END
prove_order
sed 's/m(/tmp(/g;s/j(/m(/g;s/tmp(/j(/g' "$tmp/input" > "$tmp/dual"
cp "$tmp/dual" "$tmp/input"
prove_order
sed '/^cnf(h,/d' "$tmp/dual" > "$tmp/input"
reject_order
echo 'Lattice comparisons through dual endpoints passed'

# Projecting a nested meet can expose a smaller comparison. A second
# application uses the same law with different arguments.
cat "$tmp/basis" > "$tmp/input"
cat >> "$tmp/input" <<'END'
cnf(h,axiom,m(X,j(Y,m(Z,j(Y,W))))=m(X,j(Y,m(Z,j(W,m(Y,j(X,W))))))).
cnf(goal,negated_conjecture,m(a,j(b,m(c,j(b,d))))!=m(a,j(b,m(c,j(d,m(a,m(b,c))))))).
END
prove_order
sed 's/m(/tmp(/g;s/j(/m(/g;s/tmp(/j(/g' "$tmp/input" > "$tmp/dual"
cp "$tmp/dual" "$tmp/input"
prove_order
sed '/^cnf(h,/d' "$tmp/dual" > "$tmp/input"
reject_order
echo 'Lattice comparisons through projected factors passed'

# A weak lattice law can imply a decomposition in a uniquely complemented
# lattice. Neither the decomposition nor distributivity is an input.
cat > "$tmp/comp" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(low,axiom,m(X,n(X))=bottom).
cnf(high,axiom,j(X,n(X))=top).
cnf(unique,axiom,cond(j(X,Y),top,cond(m(X,Y),bottom,n(X),Y),Y)=Y).
END
echo 'cnf(h,axiom,m(X,j(Y,m(X,Z)))=m(X,j(Y,m(Z,j(X,m(Y,Z)))))).' > "$tmp/weak"
cat "$tmp/basis" "$tmp/comp" "$tmp/weak" "$tmp/goal" > "$tmp/input"
prove_order
grep -q 'cond(' "$tmp/proof"
sed 's/m(/tmp(/g;s/j(/m(/g;s/tmp(/j(/g' "$tmp/input" > "$tmp/reverse"
cp "$tmp/reverse" "$tmp/input"
prove_order
cat > "$tmp/anti" <<'END'
cnf(order,axiom,m(b,a)=a).
cnf(goal,negated_conjecture,j(n(b),n(a))!=n(a)).
END
cat "$tmp/basis" "$tmp/comp" "$tmp/weak" "$tmp/anti" > "$tmp/input"
prove_order
sed '/^cnf(order,/d' "$tmp/input" > "$tmp/unordered"
cp "$tmp/unordered" "$tmp/input"
reject_order
for law in cond low high unique h; do
  cat "$tmp/basis" "$tmp/comp" "$tmp/weak" "$tmp/goal" | grep -v "^cnf($law," > "$tmp/input"
  reject_order
done
for change in 's/n(X),Y),Y/n(Y),Y),Y/' 's/top,cond/bottom,cond/' 's/cond(X,X,Y,Z)/cond(X,Z,Y,Z)/' \
              's/m(X,Y),bottom/m(X,X),bottom/' 's/),Y)=Y/),X)=Y/'; do
  cat "$tmp/basis" > "$tmp/input"
  sed "$change" "$tmp/comp" >> "$tmp/input"
  cat "$tmp/weak" "$tmp/goal" >> "$tmp/input"
  reject_order
done
echo 'Unique complement proofs, duality and guard refusals passed'

# Function definitions must be rewritten one occurrence at a time,
# including in hypotheses and on both sides of the actual goal.
grep -v '^cnf(i' "$tmp/basis" > "$tmp/core"
sed 's/\([^,]*,[^,]*,\)\([^=]*\)=\(.*\))\./\1\3=\2)./' "$tmp/core" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(a,a)!=a).' >> "$tmp/input"
prove_order
cat > "$tmp/defs" <<'END'
cnf(upper,axiom,u(X,Y,Z)=m(X,j(Y,Z))).
cnf(lower,axiom,j(m(X,Y),m(X,Z))=l(X,Y,Z)).
END
cat "$tmp/core" "$tmp/defs" > "$tmp/input"
cat >> "$tmp/input" <<'END'
cnf(h,axiom,u(X,Y,Z)=l(X,Y,Z)).
cnf(goal,negated_conjecture,u(a,b,c)!=l(a,b,c)).
END
prove_order
grep -Eq '^cnf\(lo.*(u|l)\(' "$tmp/proof"
cat "$tmp/core" "$tmp/defs" > "$tmp/input"
cat >> "$tmp/input" <<'END'
cnf(h,axiom,u(X,Y,Z)=l(X,Y,Z)).
cnf(goal,negated_conjecture,j(a,m(b,c))!=m(j(a,b),j(a,c))).
END
prove_order
cat "$tmp/core" > "$tmp/input"
cat >> "$tmp/input" <<'END'
cnf(mix,axiom,p(X,Y)=m(X,j(Y,k))).
cnf(h,axiom,p(Y,X)=m(Y,X)).
cnf(ord,axiom,m(a,b)=b).
cnf(goal,negated_conjecture,p(a,b)!=b).
END
prove_order
cp "$tmp/input" "$tmp/mixed"
for change in '/^cnf(ord,/d' 's/p(Y,X)=m(Y,X)/p(Y,Y)=m(Y,Y)/' 's/p(a,b)!=b/p(a,b)!=a/'; do
  sed "$change" "$tmp/mixed" > "$tmp/input"
  reject_order
done
for def in 'p(X,X)=m(X,X)' 'p(X,Y)=j(X,p(X,Y))' 'p(X,Y)=q(X,Y)'; do
  cat "$tmp/core" > "$tmp/input"
  echo "cnf(bad,axiom,$def)." >> "$tmp/input"
  echo 'cnf(cycle,axiom,q(X,Y)=p(X,Y)).' >> "$tmp/input"
  echo 'cnf(goal,negated_conjecture,p(a,b)!=m(a,b)).' >> "$tmp/input"
  reject_order
done
echo 'Defined operations, fixed arguments and ground hypotheses passed'
