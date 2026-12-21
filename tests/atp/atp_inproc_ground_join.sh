#!/usr/bin/env bash
# One grounded equation can close many disjoint differences in a clause.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
prove() {
  timeout 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
  grep -q '^tptp lane ground-join ' "$tmp/log"
  test "$(grep -c 'inference(instantiate,' "$tmp/out")" = "$1"
  grep -q 'inference(consequence,' "$tmp/out"
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check" || { tail -7 "$tmp/check"; exit 1; }
  done
}
reject() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/edited" > "$tmp/check"
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/check" || { cat "$tmp/check"; exit 1; }
  done
}
cat > "$tmp/input" <<'PROBLEM'
cnf(sw,axiom,f(X,Y)=g(Y,X)).
cnf(erase,axiom,h(X)=X).
cnf(side,axiom, (p(X) | q(X))).
cnf(goal,negated_conjecture,t(f(a,b),g(d,c),s(h(d),f(a,b))) != t(g(b,a),f(c,d),s(d,g(b,a)))).
PROBLEM
prove 3
sed -E '/inference\(instantiate,/s/f\(a,b\)/f(b,b)/g' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed -E '/inference\(consequence,/s/,dt2,/,dt1,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed 's/s(d,g(b,a))/s(d,g(a,b))/' "$tmp/input" > "$tmp/mutated"
mv "$tmp/mutated" "$tmp/input"
timeout 14 "$solver" --proof --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
if grep -q '^% SZS status Unsatisfiable ' "$tmp/out"; then
  exit 1
fi

# A goal larger than the fixed CNF serialization buffer. Preserve the
# original file leaf, certify the common rewrite once and check it again
# with the hypothesis removed.
awk 'BEGIN {
  print "cnf(sw,axiom,f(X,Y)=g(Y,X))."
  print "cnf(side,axiom,(p(X)|q(X)))."
  a="f(a,b)"; b="g(b,a)"
  for(i=0;i<8;i++){a="combine("a","a","a")"; b="combine("b","b","b")"}
  print "cnf(goal,negated_conjecture,pair("a","a")!=pair("b","b"))."
}' > "$tmp/input"
test "$(wc -c < "$tmp/input")" -gt 262144
prove 1
cp "$tmp/out" "$tmp/edited"
sed '1d' "$tmp/input" > "$tmp/mutated"
mv "$tmp/mutated" "$tmp/input"
reject
# Each parent has the same repeated argument internally. The arguments
# of the two parents only become equal after the child joins.
awk 'BEGIN {
  print "cnf(base,axiom,f(X,Y)=g(Y,X))."
  print "cnf(level,axiom,pack(I,X,X,X)=unpack(X,X,X,I))."
  print "cnf(side,axiom,(p(gj0)|q(X)))."
  a="f(a,b)"; b="g(b,a)"
  for(i=1;i<=9;i++){a="pack(k"i","a","a","a")"; b="unpack("b","b","b",k"i")"}
  print "cnf(goal,negated_conjecture,"a"!="b")."
}' > "$tmp/input"
prove 10
grep -q 'introduced(definition' "$tmp/out"
if grep -q '^cnf(ga[0-9]*,axiom,gj0 =' "$tmp/out"; then exit 1; fi
sed '/^cnf(ga0,/s/pack(k1,/pack(k2,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed '/^cnf(gj_end,/s/,ga0,/,ga1,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject

# Distinct variables in a right side are allowed. A repeated variable
# cannot be given two values in an attempt to match either side.
cat > "$tmp/input" <<'PROBLEM'
cnf(base,axiom,f(X,Y)=g(Y,X)).
cnf(pair,axiom,src(I,X,X)=dst(X,X,I)).
cnf(side,axiom,(p(gj0)|q(X))).
cnf(goal,negated_conjecture,src(k,f(a,b),f(a,b))!=dst(g(b,a),g(b,c),k)).
PROBLEM
timeout 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Satisfiable ' "$tmp/out"
if grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"; then exit 1; fi

# Either a=b or the two lookups can trade places. In the first branch
# the payloads are equal by congruence. Exercise both literal orders.
for clause in 'X=Y | w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U)' \
              'w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U) | Y=X'; do
  cat > "$tmp/input" <<PROBLEM
cnf(move,axiom,($clause)).
cnf(goal,negated_conjecture,w(w(r,i,read(r,j)),j,read(r,i))!=w(w(r,j,read(r,i)),i,read(r,j))).
PROBLEM
  prove 1
  grep -q '^cnf(dt2,.*inference(consequence,.*\[dt1\]' "$tmp/out"
  sed '/^cnf(dt1,/s/read(r,j)/other/g' "$tmp/out" > "$tmp/edited"
  ! cmp -s "$tmp/edited" "$tmp/out"
  reject
  sed '/^cnf(dt2,/s/read(r,j)/read(r,i)/' "$tmp/out" > "$tmp/edited"
  ! cmp -s "$tmp/edited" "$tmp/out"
  reject
done

# Equal indices impose no constraint on two unrelated payloads.
cat > "$tmp/input" <<'PROBLEM'
cnf(move,axiom,(X=Y | w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U))).
cnf(goal,negated_conjecture,w(w(r,i,u),j,v)!=w(w(r,j,v),i,u)).
PROBLEM
timeout 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Satisfiable ' "$tmp/out"
! grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"
# All variables here have legitimate substitutions. An invalid consequence
# from the disjunction would nevertheless close this satisfiable input.
cat > "$tmp/edited" <<PROOF
cnf(c0,axiom,(X=Y | w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U)),file('$tmp/input',move)).
cnf(c1,negated_conjecture,w(w(r,i,u),j,v)!=w(w(r,j,v),i,u),file('$tmp/input',goal)).
cnf(dt1,plain,(i=j | w(w(r,i,u),j,v)=w(w(r,j,v),i,u)),inference(instantiate,[status(thm)],[c0])).
cnf(dt2,plain,w(w(r,i,u),j,v)=w(w(r,j,v),i,u),inference(consequence,[status(thm)],[dt1])).
cnf(gj_end,plain,\$false,inference(consequence,[status(thm)],[c1,dt2])).
PROOF
reject

# Definitions expose the two sides at different depths. The proof
# needs their actual file references, including the argument aliases.
cat > "$tmp/input" <<'PROBLEM'
cnf(move,axiom,(X=Y | w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U))).
cnf(above,hypothesis,l=w(l1,j,u)).
cnf(left,hypothesis,w(r,i,v)=l1).
cnf(below,hypothesis,h=w(h1,i,v)).
cnf(right,hypothesis,h1=w(r,j,u)).
cnf(arg1,hypothesis,read(r,i)=u).
cnf(arg2,hypothesis,v=read(r,j)).
cnf(goal,negated_conjecture,l!=h).
PROBLEM
prove 1
sed '/^cnf(gj_end,/s/,c2,/,c3,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
cp "$tmp/out" "$tmp/edited"
sed '/^cnf(arg2,/s/read(r,j)/read(r,k)/' "$tmp/input" > "$tmp/changed"
mv "$tmp/changed" "$tmp/input"
reject
timeout 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
! grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
! grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"

# A ground guard must close even when large terms acquire names.
awk 'BEGIN {
  print "cnf(move,axiom,(X=Y | w(w(A,X,U),Y,V)=w(w(A,Y,V),X,U)))."
  a=b="z"
  for(i=1;i<=8;i++){
    x="i"i; y="j"i
    a="w(w("a","x",read("a","y")),"y",read("a","x"))"
    b="w(w("b","y",read("b","x")),"x",read("b","y"))"
  }
  print "cnf(goal,negated_conjecture,"a"!="b")."
}' > "$tmp/input"
prove 8
grep -q 'introduced(definition' "$tmp/out"

# Resolve the denied predicate to expose a ground disequality. The
# two sides have no normal form. They coincide after a few steps.
for clause in 'ok(T) | ap(T,T)!=ap(f,ap(T,T))' \
              'ap(f,ap(T,T))!=ap(T,T) | ok(T)'; do
  cat > "$tmp/input" <<PROBLEM
cnf(comp,axiom,ap(ap(ap(b,X),Y),Z)=ap(X,ap(Y,Z))).
cnf(app,axiom,ap(ap(ap(s,X),Y),Z)=ap(ap(X,Z),ap(Y,Z))).
cnf(id,axiom,ap(i,X)=X).
cnf(rule,axiom,($clause)).
cnf(deny,negated_conjecture,~ok(ap(ap(s,ap(b,f)),i))).
PROBLEM
  timeout 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
  grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"
  grep -q '^cnf(dt1,.*inference(resolution,' "$tmp/out"
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check"
  done
  sed '/^cnf(dt1,/s/ap(b,f)/ap(b,g)/' "$tmp/out" > "$tmp/edited"
  ! cmp -s "$tmp/edited" "$tmp/out"
  reject
  sed '/^cnf(dt2,/d' "$tmp/out" > "$tmp/edited"
  reject
done

# The final instance introduces a new parent of two terms already
# identified by earlier sweeps. Close the full set simultaneously.
cat > "$tmp/input" <<'PROBLEM'
cnf(comp,axiom,ap(ap(ap(b,X),Y),Z)=ap(X,ap(Y,Z))).
cnf(dup,axiom,ap(ap(w,X),Y)=ap(ap(Y,X),X)).
cnf(rule,axiom,(ap(T,f)!=ap(f,ap(T,f)) | ok(T))).
cnf(deny,negated_conjecture,~ok(ap(ap(b,ap(ap(b,ap(w,w)),ap(ap(b,ap(b,w)),b))),b))).
PROBLEM
timeout 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"
for profile in 1 native; do
  THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/out" > "$tmp/check"
  grep -q '^% SZS status VerifiedGood ' "$tmp/check"
done
sed '/^cnf(dt4,/d' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject

# Resolving the guard is mandatory. The negative unit cannot
# instantiate a shared variable differently in each argument.
cat > "$tmp/input" <<'PROBLEM'
cnf(cond,axiom,(ok(X,X) | rhs(f(X))!=X)).
cnf(law,axiom,rhs(f(X))=X).
cnf(deny,negated_conjecture,~ok(a,b)).
PROBLEM
timeout 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Satisfiable ' "$tmp/out"
! grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"
echo 'Nested ground rewrites, conditional equations, definitions and mutations passed'
