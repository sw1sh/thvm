#!/usr/bin/env bash
# The order solver must produce ordinary, grounded, independently checked steps.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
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
  bash "$here/check_order_trace.sh" "$tmp/proof"
}

reject_order() {
  timeout 15 "$solver" --proof --wall=5 --ueq-lane=lattice-order "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
  grep -q '^% SZS status GaveUp ' "$tmp/out"
  ! grep -q 'SZS output start' "$tmp/out"
}

# Residuation. Use fresh binary symbols and require an ordinary
# rewrite proof for each direction of each adjunction.
cat > "$tmp/division" <<'END'
cnf(left_out,axiom,j(p(X,m(l(X,Z),Y)),Z)=Z).
cnf(right_out,axiom,j(p(m(Y,r(Z,X)),X),Z)=Z).
cnf(left_in,axiom,m(l(X,j(p(X,Y),Z)),Y)=Y).
cnf(right_in,axiom,m(r(j(p(Y,X),Z),X),Y)=Y).
END
check_residual() {
  cat "$tmp/basis" "$tmp/division" > "$tmp/input"
  printf 'cnf(assumption,axiom,%s).\ncnf(goal,negated_conjecture,%s).\n' "$1" "$2" >> "$tmp/input"
  prove_order
  sed "/^cnf($3,/d" "$tmp/input" > "$tmp/missing"
  cp "$tmp/missing" "$tmp/input"
  reject_order
}
check_residual 'm(l(a,c),b)=b' 'j(p(a,b),c)!=c' left_out
check_residual 'm(r(c,b),a)=a' 'j(p(a,b),c)!=c' right_out
check_residual 'j(p(a,b),c)=c' 'm(l(a,c),b)!=b' left_in
check_residual 'j(p(a,b),c)=c' 'm(r(c,b),a)!=a' right_in
# A wrong order of the factors must not acquire a bound.
cat "$tmp/basis" "$tmp/division" > "$tmp/input"
echo 'cnf(h,axiom,m(l(a,c),b)=b).' >> "$tmp/input"
echo 'cnf(goal,negated_conjecture,j(p(b,a),c)!=c).' >> "$tmp/input"
reject_order
echo 'Both product adjunctions and missing directions passed'

# Absorption may put the repeated variable in either argument. In
# particular the first operation listed can be the join.
sed -e '/^cnf(b[mj],/d' -e '/^cnf(i[mj],/d' "$tmp/basis" > "$tmp/swapped"
cat >> "$tmp/swapped" <<'END'
cnf(sj,axiom,j(m(X,Y),X)=X).
cnf(sm,axiom,m(j(X,Y),X)=X).
END
cat "$tmp/swapped" "$tmp/division" > "$tmp/input"
echo 'cnf(h,axiom,m(l(a,c),b)=b).' >> "$tmp/input"
echo 'cnf(goal,negated_conjecture,j(p(a,b),c)!=c).' >> "$tmp/input"
prove_order
for left in 'm(j(Y,X),X)=X' 'X=m(j(Y,X),X)' 'X=m(X,j(Y,X))' 'm(X,j(Y,X))=X'; do
  sed "s/m(j(X,Y),X)=X/$left/" "$tmp/swapped" > "$tmp/input"
  echo 'cnf(goal,negated_conjecture,j(x,m(x,y))!=x).' >> "$tmp/input"
  prove_order
done
sed 's/m(j(X,Y),X)=X/m(j(X,Y),Y)=X/' "$tmp/swapped" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(x,j(x,y))!=x).' >> "$tmp/input"
reject_order
echo 'Both argument orders for absorption passed'

# Monotonicity and units through products absent from the input.
cat > "$tmp/units" <<'END'
cnf(lunit,axiom,p(e,X)=X).
cnf(runit,axiom,p(X,e)=X).
END
check_product() {
  cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
  printf 'cnf(order,axiom,%s).\ncnf(goal,negated_conjecture,%s).\n' "$1" "$2" >> "$tmp/input"
  prove_order
  sed "/^cnf($3,/d" "$tmp/input" > "$tmp/missing"
  cp "$tmp/missing" "$tmp/input"
  reject_order
}
check_product 'm(a,b)=a' 'm(p(a,z),p(b,z))!=p(a,z)' right_in
check_product 'm(a,b)=a' 'm(p(z,a),p(z,b))!=p(z,a)' left_in
check_product 'm(a,b)=a' 'm(l(b,z),l(a,z))!=l(b,z)' right_in
check_product 'm(a,b)=a' 'm(r(z,b),r(z,a))!=r(z,b)' left_out
check_product 'm(a,b)=a' 'm(l(z,a),l(z,b))!=l(z,a)' left_in
check_product 'm(a,b)=a' 'm(r(a,z),r(b,z))!=r(a,z)' right_out
check_product 'm(a,b)=a' 'm(e,l(a,b))!=e' runit
check_product 'm(a,b)=a' 'm(e,r(b,a))!=e' lunit
check_product 'm(e,l(a,b))=e' 'm(a,b)!=a' runit
check_product 'm(e,r(b,a))=e' 'm(a,b)!=a' lunit
check_product 'm(a,b)=a' 'l(e,a)!=a' lunit
check_product 'm(a,b)=a' 'r(a,e)!=a' runit
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(order,axiom,m(a,b)=a).' >> "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(l(b,z),l(a,z))!=l(a,z)).' >> "$tmp/input"
reject_order
echo 'Product variance, unit implications and refusal controls passed'

# Associative products may cross a residual on either side. Each
# projection needs its own independent conditional division identity.
cat > "$tmp/more" <<'END'
cnf(assoc,axiom,p(p(X,Y),Z)=p(X,p(Y,Z))).
cnf(project_right,axiom,j(X,Y)=r(X,l(j(X,Y),X))).
cnf(project_left,axiom,j(X,Y)=l(r(X,j(X,Y)),X)).
END
cat "$tmp/more" >> "$tmp/units"
check_product 'm(a,b)=a' 'r(a,l(b,a))!=b' project_right
check_product 'm(a,b)=a' 'l(r(a,b),a)!=b' project_left
check_product 'm(x,y)=x' 'p(p(a,b),d)!=p(a,p(b,d))' assoc
check_product 'm(p(a,b),r(c,d))=p(a,b)' 'j(p(a,p(b,d)),c)!=c' assoc
check_product 'm(p(b,d),l(a,c))=p(b,d)' 'j(p(p(a,b),d),c)!=c' assoc
check_product 'm(p(a,b),r(c,d))=p(a,b)' 'm(p(b,d),l(a,c))!=p(b,d)' assoc
check_product 'm(p(b,d),l(a,c))=p(b,d)' 'm(p(a,b),r(c,d))!=p(a,b)' assoc
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,r(a,l(b,a))!=b).' >> "$tmp/input"
reject_order
echo 'Associative transfers and conditional division identities passed'

# Screen the two different stabilizer laws and rotation at the unit.
check_product 'm(a,b)=a' 'l(a,a)!=e' project_left
check_product 'm(a,b)=a' 'r(a,a)!=e' project_right
check_product 'm(b,c)=b' 'l(p(a,c),e)!=r(e,p(a,c))' assoc
check_product 'j(p(a,b),e)=e' 'j(p(b,a),e)!=e' assoc
check_product 'j(p(a,b),b)=b' 'j(a,e)!=e' project_right
check_product 'j(p(b,a),b)=b' 'j(a,e)!=e' project_left
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(order,axiom,j(p(a,b),c)=c).' >> "$tmp/input"
echo 'cnf(goal,negated_conjecture,j(p(b,a),c)!=c).' >> "$tmp/input"
reject_order
echo 'Derived stabilizers and rotation at the unit passed'

# Prove inverses for division into the unit. Do not treat arbitrary
# elements as invertible, nor assume their multiplication commutes.
check_product 'm(a,b)=a' 'p(l(a,e),l(l(a,e),e))!=e' project_left
check_product 'm(a,b)=a' 'p(l(l(a,e),e),l(a,e))!=e' project_right
check_product 'm(a,b)=a' 'p(p(c,l(c,e)),l(l(c,e),e))!=c' assoc
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,p(a,l(a,e))!=e).' >> "$tmp/input"
reject_order
echo 'Both derived inverses and a noninvertible control passed'

# Materialize the intermediate division for a nested product.
check_product 'm(a,b)=a' 'l(p(p(c,l(c,e)),d),e)!=l(d,e)' assoc
check_product 'm(a,b)=a' 'l(p(d,p(c,l(c,e))),e)!=l(d,e)' assoc
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,l(p(p(a,l(a,e)),b),c)!=l(b,c)).' >> "$tmp/input"
reject_order
echo 'Nested product bounds at the unit passed'

# Cross two projected factors. Product residuals preserve opposite
# orders in their arguments. Dropping the order must keep this open.
check_product 'm(a,b)=a' 'm(p(a,l(a,e)),p(b,l(b,e)))!=p(a,l(a,e))' assoc
check_product 'm(a,b)=a' 'j(p(p(a,l(a,e)),l(l(b,e),e)),b)!=b' project_right
check_product 'm(c,c)=c' 'p(p(r(a,l(c,a)),l(r(a,l(c,a)),e)),l(l(j(a,c),e),e))!=j(a,c)' assoc
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,m(p(a,l(a,e)),p(b,l(b,e)))!=p(a,l(a,e))).' >> "$tmp/input"
reject_order
echo 'Order-sensitive projection products passed'

# Only the factors proved to commute on independent variables may
# exchange places. Arbitrary products and arbitrary negative factors
# must remain ordered.
check_product 'm(c,c)=c' 'p(p(a,l(a,e)),l(b,e))!=p(l(b,e),p(a,l(a,e)))' assoc
check_product 'm(c,c)=c' 'p(p(l(r(a,c),a),l(l(r(a,c),a),e)),l(l(j(a,c),e),e))!=j(a,c)' assoc
cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,p(l(a,e),l(b,e))!=p(l(b,e),l(a,e))).' >> "$tmp/input"
reject_order
echo 'Exchange of independently derived factors passed'

# Normalize both components of compound equations only with
# operations whose two projection equations have been proved.
check_coordinates() {
  cat "$tmp/swapped" "$tmp/division" "$tmp/units" > "$tmp/input"
  echo 'cnf(pairing,axiom,blend(X,Y)=p(p(X,l(X,e)),l(l(Y,e),e))).' >> "$tmp/input"
  printf 'cnf(goal,negated_conjecture,%s).\n' "$1" >> "$tmp/input"
  "$2"
}
for op in m j l r p; do
  check_coordinates "$op(blend(a,b),blend(c,d))!=blend($op(a,c),$op(b,d))" prove_order
  check_coordinates "$op(blend(a,b),blend(c,d))!=blend($op(a,d),$op(b,c))" reject_order
done
check_coordinates 'blend(j(a,m(b,c)),j(d,m(f,g)))!=j(blend(a,d),m(blend(b,f),blend(c,g)))' prove_order
echo 'Compound equations and crossed argument controls passed'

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
