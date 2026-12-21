#!/usr/bin/env bash
# All fresh symbols here are local to the fixture. The input itself
# supplies the meaning of implication and both conditional rules.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12

cat > "$tmp/core" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(contract,axiom,post(i(v(S,S),S))=ok).
cnf(weak,axiom,post(i(X,v(Y,X)))=ok).
cnf(comm,axiom,post(i(v(P,Q),v(Q,P)))=ok).
cnf(lift,axiom,post(i(i(A,B),i(v(C,A),v(C,B))))=ok).
cnf(arrow,axiom,i(U,V)=v(n(U),V)).
cnf(use,axiom,cond(post(A),ok,th(A),ok)=ok).
cnf(detach,axiom,cond(th(i(Y,X)),ok,cond(th(Y),ok,th(X),ok),ok)=ok).
END
cat > "$tmp/defs" <<'END'
cnf(both,axiom,b(A,B)=n(v(n(A),n(B)))).
cnf(iff,axiom,e(A,B)=b(i(A,B),i(B,A))).
END

prove_detachment() {
  timeout 18 "$solver" --proof --wall=5 --ueq-lane=detachment "$tmp/input" > "$tmp/proof" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
  grep -Eq '^tptp lane detachment .* r=1' "$tmp/log"
  test "$(grep -c '^% SZS output start ' "$tmp/proof")" -eq 1
  test "$(grep -c '^% SZS output end ' "$tmp/proof")" -eq 1
  grep -q 'inference(rw,' "$tmp/proof"
  grep -q 'inference(instantiate,' "$tmp/proof"
  grep -q '\$false' "$tmp/proof"
  timeout 18 "$cli" --check --szs "$tmp/proof" > "$tmp/replay" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
}

reject_detachment() {
  timeout 18 "$solver" --proof --wall=5 --ueq-lane=detachment "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
  grep -q '^% SZS status GaveUp ' "$tmp/out"
  ! grep -q 'SZS output start' "$tmp/out"
}

for goal in 'i(p,p)' 'v(p,n(p))' 'i(p,n(n(p)))' 'i(n(n(p)),p)' \
            'i(v(q,q),q)' 'i(b(p,q),p)' 'e(i(p,q),v(n(p),q))' \
            'i(b(i(p,q),i(q,r)),i(p,r))' 'e(v(p,b(q,r)),b(v(p,q),v(p,r)))'; do
  cat "$tmp/core" "$tmp/defs" > "$tmp/input"
  printf 'cnf(goal,negated_conjecture,th(%s)!=ok).\n' "$goal" >> "$tmp/input"
  prove_detachment
done
timeout 18 "$solver" --proof --wall=10 "$tmp/input" > "$tmp/default" 2> "$tmp/log"
cmp "$tmp/proof" "$tmp/default"
for shorten in 0 1; do
  THVM_ATP_PROOF_SHORTEN=$shorten timeout 18 "$solver" --proof --wall=5 --ueq-lane=detachment \
    "$tmp/input" > "$tmp/proof$shorten" 2> "$tmp/log"
  THVM_PROOFCHECK_STRICT=native timeout 18 "$cli" --check --szs "$tmp/proof$shorten" > "$tmp/replay"
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
done
test "$(grep -c 'inference(instantiate,' "$tmp/proof1")" -lt "$(grep -c 'inference(instantiate,' "$tmp/proof0")"
test "$(grep -c 'inference(rw,' "$tmp/proof1")" -eq "$(grep -c 'inference(rw,' "$tmp/proof0")"
timeout 18 "$cli" --schedule --cores=2 --proof --szs --wall=10 "$tmp/input" > "$tmp/cli" 2> "$tmp/log"
grep -q 'schedule winner: detachment' "$tmp/log"
timeout 18 "$cli" --check --szs "$tmp/cli" > "$tmp/replay"
grep -q '^% SZS status VerifiedGood ' "$tmp/replay"

for goal in 'p' 'i(p,q)' 'i(v(p,q),p)' 'b(p,n(p))' 'e(i(p,q),i(q,p))'; do
  cat "$tmp/core" "$tmp/defs" > "$tmp/input"
  printf 'cnf(goal,negated_conjecture,th(%s)!=ok).\n' "$goal" >> "$tmp/input"
  reject_detachment
done
for change in '/^cnf(lift,/d' '/^cnf(use,/d' '/^cnf(arrow,/d' \
              's/cond(X,X,Y,Z)=Y/cond(X,X,Y,Z)=Z/' \
              's/th(i(Y,X))/th(i(X,Y))/' 's/th(Y),ok,th(X)/th(Y),other,th(X)/' \
              's/v(n(U),V)/v(n(V),U)/' 's/v(Y,X)/v(X,Y)/' 's/v(C,B)/v(A,B)/'; do
  sed "$change" "$tmp/core" > "$tmp/input"
  echo 'cnf(goal,negated_conjecture,th(i(p,n(n(p))))!=ok).' >> "$tmp/input"
  reject_detachment
done
echo 'Conditional detachment proofs, replay and refusals passed'


# Only a postulate can serve as the implication in this encoding.
# An intermediate theorem must keep the same variable in both places.
cat > "$tmp/chain" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(seed,axiom,given(a)=ok).
cnf(start,axiom,cond(given(X),ok,th(X),ok)=ok).
cnf(edge,axiom,post(i(X,f(X)))=ok).
cnf(finish,axiom,post(i(f(X),g(X,X)))=ok).
cnf(rule,axiom,cond(th(X),ok,cond(post(i(X,Y)),ok,th(Y),ok),ok)=ok).
cnf(goal,negated_conjecture,th(g(f(a),f(a)))!=ok).
END
cp "$tmp/chain" "$tmp/input"
prove_detachment
sed 's/cond(th(X),ok,cond(post(i(X,Y)),ok/cond(post(i(X,Y)),ok,cond(th(X),ok/' "$tmp/chain" > "$tmp/input"
prove_detachment
for change in '/^cnf(edge,/d' '/^cnf(seed,/d' 's/g(f(a),f(a))/g(f(a),f(b))/' \
              's/post(i(X,Y)),ok,th(Y)/post(i(X,Y)),no,th(Y)/' 's/cond(X,X,Y,Z)=Y/cond(X,X,Y,Z)=Z/'; do
  sed "$change" "$tmp/chain" > "$tmp/input"
  reject_detachment
done
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(post,axiom,edge(i(X,h(X)))=ok).
cnf(first,axiom,th(i(h(U),k(U,U)))=ok).
cnf(rule,axiom,cond(th(i(Y,Z)),ok,cond(edge(i(X,Y)),ok,th(i(X,Z)),ok),ok)=ok).
cnf(goal,negated_conjecture,th(i(w,k(w,w)))!=ok).
END
prove_detachment
sed 's/k(w,w)/k(w,b)/' "$tmp/input" > "$tmp/wrong"
cp "$tmp/wrong" "$tmp/input"
reject_detachment
echo 'One-premise and two-premise conditional chains passed'

# Backward alone would enumerate 3^10 words before reaching this
# source. The forward side has one applicable rule at each step.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(seed,axiom,th(b(a(c(c(a(b(b(c(c(b(z)))))))))))=ok).
cnf(a,axiom,cond(th(a(X)),ok,th(X),ok)=ok).
cnf(b,axiom,cond(th(b(X)),ok,th(X),ok)=ok).
cnf(c,axiom,cond(th(c(X)),ok,th(X),ok)=ok).
cnf(goal,negated_conjecture,th(z)!=ok).
END
prove_detachment
sed '/^cnf(b,/d' "$tmp/input" > "$tmp/missing"
cp "$tmp/missing" "$tmp/input"
reject_detachment
echo 'Branching conditional chain and missing transition passed'

# Both the major premise i(r(U,V),s(V,U)) and the minor r(a,b)
# have to be derived. No input fact can fill either final position.
cat > "$tmp/join" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(left,axiom,th(k)=ok).
cnf(right,axiom,th(g(a,b))=ok).
cnf(maj,axiom,th(i(k,i(r(U,V),s(V,U))))=ok).
cnf(min,axiom,th(i(g(X,Y),r(X,Y)))=ok).
cnf(goal,negated_conjecture,th(s(b,a))!=ok).
END
for law in 'cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)' \
           'cond(th(A),ok,cond(th(i(A,B)),ok,th(B),ok),ok)'; do
  cat "$tmp/join" > "$tmp/input"
  printf 'cnf(det,axiom,%s=ok).\n' "$law" >> "$tmp/input"
  prove_detachment
  sed 's/s(b,a)/s(a,b)/' "$tmp/input" > "$tmp/wrong"
  cp "$tmp/wrong" "$tmp/input"
  reject_detachment
done
echo 'Two derived premises and variable permutation passed'

# A diagonal instance adds nothing beyond the general fact. The two
# occurrences in the diagonal are essential to this test.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(det,axiom,cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)=ok).
cnf(diagonal,axiom,th(h(A,A))=ok).
cnf(seed,axiom,th(p)=ok).
cnf(to_diag,axiom,th(i(p,h(q,q)))=ok).
cnf(to_other,axiom,th(i(p,h(q,r)))=ok).
cnf(goal,negated_conjecture,th(unrelated)!=ok).
END
reject_detachment
grep -q '^condensed detachment: .* 5 formulas' "$tmp/log"
sed 's/th(unrelated)/th(h(q,r))/' "$tmp/input" > "$tmp/offdiag"
cp "$tmp/offdiag" "$tmp/input"
prove_detachment
echo 'Subsumption distinguishes diagonal and off-diagonal terms'

# Match an unselected major against the goal and look up its required
# premise before either formula becomes active. Either order can close.
for order in 'major minor' 'minor major'; do
  cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(det,axiom,cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)=ok).
cnf(goal,negated_conjecture,th(f(v))!=ok).
END
  for which in $order; do
    case $which in
      major) echo 'cnf(m,axiom,th(i(h(A,A),f(A)))=ok).';;
      minor) echo 'cnf(n,axiom,th(h(v,v))=ok).';;
    esac >> "$tmp/input"
  done
  prove_detachment
  grep -q '^detachment: 0 calls,' "$tmp/log"
  sed 's/h(v,v)/h(v,w)/' "$tmp/input" > "$tmp/nonmatch"
  cp "$tmp/nonmatch" "$tmp/input"
  reject_detachment
done
echo 'Conditional goal lookup in both arrival orders passed'

# A known consequent makes an implication redundant as a major
# premise. It can still be the minor premise of another deduction.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(det,axiom,cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)=ok).
cnf(b,axiom,th(b)=ok).
cnf(covered,axiom,th(i(X,b))=ok).
cnf(use,axiom,th(i(i(x,b),d))=ok).
cnf(goal,negated_conjecture,th(w)!=ok).
END
reject_detachment
grep -q '^condensed detachment: 1 pairs, 4 formulas,' "$tmp/log"
echo 'Covered consequents remain available as minor premises'

# Distribution of implication when both rules require the cited
# implication to be a postulate. Intermediates repeat whole subterms.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(contract,axiom,post(i(v(A,A),A))=ok).
cnf(weak,axiom,post(i(A,v(B,A)))=ok).
cnf(comm,axiom,post(i(v(A,B),v(B,A)))=ok).
cnf(swap,axiom,post(i(v(A,v(B,C)),v(B,v(A,C))))=ok).
cnf(lift,axiom,post(i(i(A,B),i(v(C,A),v(C,B))))=ok).
cnf(arrow,axiom,i(U,V)=v(n(U),V)).
cnf(use,axiom,cond(post(A),ok,th(A),ok)=ok).
cnf(det,axiom,cond(th(Y),ok,cond(post(i(Y,X)),ok,th(X),ok),ok)=ok).
cnf(pre,axiom,cond(th(i(Y,Z)),ok,cond(post(i(X,Y)),ok,th(i(X,Z)),ok),ok)=ok).
cnf(goal,negated_conjecture,th(i(i(a,i(b,c)),i(i(a,b),i(a,c))))!=ok).
END
prove_detachment
sed 's/i(a,c))))!=/i(a,d))))!=/' "$tmp/input" > "$tmp/nonimp"
! cmp -s "$tmp/input" "$tmp/nonimp"
cp "$tmp/nonimp" "$tmp/input"
reject_detachment
echo 'Distribution by restricted conditional chains passed'

# Reverse negation in the antecedent by composing derived implications.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(det,axiom,cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)=ok).
cnf(weak,axiom,th(i(X,i(Y,X)))=ok).
cnf(trans,axiom,th(i(i(X,Y),i(i(Y,Z),i(X,Z))))=ok).
cnf(join,axiom,th(i(i(i(X,Y),Y),i(i(Y,X),X)))=ok).
cnf(neg,axiom,th(i(i(n(X),n(Y)),i(Y,X)))=ok).
cnf(goal,negated_conjecture,th(i(i(n(a),b),i(n(b),a)))!=ok).
END
prove_detachment
grep -Eq '^implication path: [1-9][0-9]* edges' "$tmp/log"
cp "$tmp/input" "$tmp/trans"
for change in '/^cnf(trans,/d' 's/i(n(b),a)/i(n(b),d)/'; do
  sed "$change" "$tmp/trans" > "$tmp/input"
  reject_detachment
done
echo 'Transitive implication paths and missing law passed'

# Two edges alone do not make a transitive connective. A single
# unrelated ground instance does not supply the universal law either.
cat > "$tmp/input" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(det,axiom,cond(th(i(A,B)),ok,cond(th(A),ok,th(B),ok),ok)=ok).
cnf(left,axiom,th(i(a,b))=ok).
cnf(right,axiom,th(i(b,c))=ok).
cnf(goal,negated_conjecture,th(i(a,c))!=ok).
END
reject_detachment
echo 'cnf(other,axiom,th(i(i(q,r),i(i(r,s),i(q,s))))=ok).' >> "$tmp/input"
reject_detachment
echo 'cnf(all,axiom,th(i(i(X,Y),i(i(Y,Z),i(X,Z))))=ok).' >> "$tmp/input"
prove_detachment
echo 'Transitive composition needs a matching law'

# Multiple conditionals can have separate test equations. Every
# condition must hold on the same subject and at the right value.
cat > "$tmp/many" <<'END'
cnf(cond,axiom,cond(X,X,Y,Z)=Y).
cnf(all,axiom,all(X,X,Y,Z)=Y).
cnf(start,axiom,r(box(z))=red).
cnf(second,axiom,s(box(z))=blue).
cnf(edge,axiom,cond(r(U),red,q(U),green)=green).
cnf(cycle,axiom,cond(q(X),green,r(X),red)=red).
cnf(merge,axiom,all(pair(q(X),s(X)),pair(green,blue),v(X),yes)=yes).
cnf(close,axiom,all(triple(v(X),r(X),v(X)),triple(yes,red,yes),a,b)=b).
cnf(goal,negated_conjecture,a!=b).
END
cp "$tmp/many" "$tmp/input"
prove_detachment
for change in '/^cnf(all,/d' '/^cnf(cond,/d' '/^cnf(start,/d' 's/s(box(z))/s(box(t))/' \
              's/s(box(z))=blue/s(box(z))=red/' 's/pair(green,blue)/other(green,blue)/' \
              's/green,blue),v(X)/green,blue),v(other)/' 's/yes,red,yes/yes,red,no/'; do
  sed "$change" "$tmp/many" > "$tmp/input"
  reject_detachment
done
# This input exceeds the bounded symbolic search's clause count.
for ((i = 1; i <= 150; i++)); do
  printf 'cnf(unrelated%s,axiom,r(t%s)=red).\n' "$i" "$i"
done > "$tmp/input"
cat "$tmp/many" >> "$tmp/input"
prove_detachment
echo 'Conjunctive predicate chains and distinct subjects passed'

# A derivation must fail replay if a cited condition no longer holds.
cat "$tmp/core" > "$tmp/input"
echo 'cnf(goal,negated_conjecture,th(i(p,n(n(p))))!=ok).' >> "$tmp/input"
prove_detachment
sed 's/,plain,ok != ok,/,plain,ok != other,/' "$tmp/proof" > "$tmp/bad"
! cmp -s "$tmp/proof" "$tmp/bad"
timeout 18 "$cli" --check --szs "$tmp/bad" > "$tmp/negative" 2>&1
grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/negative"

here=$(cd "$(dirname "$0")" && pwd)
"${CC:-cc}" -std=c11 -O2 "$here/detachment_terms.c" -o "$tmp/terms"
"$tmp/terms" > "$tmp/expected"
test "$(wc -l < "$tmp/expected")" -eq 570
while read -r valid goal; do
  cat "$tmp/core" > "$tmp/input"
  printf 'cnf(goal,negated_conjecture,th(%s)!=ok).\n' "$goal" >> "$tmp/input"
  if [[ $valid == 1 ]]; then
    prove_detachment
  else
    reject_detachment
  fi
done < "$tmp/expected"
echo 'Detachment agrees with all 570 two-atom truth tables through size seven'
