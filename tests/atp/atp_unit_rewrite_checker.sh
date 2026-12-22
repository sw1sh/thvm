#!/usr/bin/env bash
set -euo pipefail
checker=${1:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8

cat > "$tmp/original.p" <<'INPUT'
cnf(pair,axiom,f(g(X,Y),g(X,Y))=h(X,Y)).
cnf(comm,axiom,g(X,Y)=g(Y,X)).
cnf(goal,negated_conjecture,f(g(a,b),g(a,b))!=h(b,a)).
cnf(source,axiom,p(X)!=b).
cnf(body,axiom,p(X)=t(X,s(s(z)))).
cnf(first,axiom,s(z)=d).
cnf(second,axiom,s(d)=e).
cnf(other,axiom,s(u)=e).
INPUT
awk -v path="$tmp/original.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/original.p" > "$tmp/ok.tstp"
cat >> "$tmp/ok.tstp" <<'PROOF'
cnf(compact,plain,b!=t(X,e),inference(definition_folding,[status(thm)],[source,body,first,second])).
cnf(swap,plain,f(g(X,Y),g(X,Y))=h(Y,X),inference(superposition,[status(thm)],[pair,comm])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[goal,swap])).
PROOF
sed 's/first,second/first,other/' "$tmp/ok.tstp" > "$tmp/wrong-def.tstp"
sed 's/h(Y,X)/h(Y,Y)/' "$tmp/ok.tstp" > "$tmp/wrong-var.tstp"
sed 's/\[pair,comm\]/[pair,other]/' "$tmp/ok.tstp" > "$tmp/wrong-rule.tstp"
for name in ok wrong-def wrong-var wrong-rule; do
  timeout 12 "$checker" --check --szs "$tmp/$name.tstp" > "$tmp/$name.check"
  if [[ $name == ok ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
  fi
done

# The shared Y must be zero on both sides, even with the goal reversed.
cat > "$tmp/pivot.p" <<'INPUT'
cnf(law,axiom,j(X,j(c(X),Y))=j(Y,j(Z,c(Z)))).
cnf(goal,negated_conjecture,j(z,j(z,c(z)))!=j(U,j(c(U),z))).
cnf(mismatch,negated_conjecture,j(b,j(z,c(z)))!=j(U,j(c(U),z))).
INPUT
for goal in goal mismatch; do
  awk -v file="$tmp/pivot.p" -v goal="$goal" -F'[(),]' '
    $2 == "law" || $2 == goal {
      printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), file, $2
    }
  ' "$tmp/pivot.p" > "$tmp/pivot.tstp"
  printf 'cnf(done,plain,$false,inference(resolution,[status(thm)],[law,%s])).\n' "$goal" >> "$tmp/pivot.tstp"
  timeout 12 "$checker" --check --szs "$tmp/pivot.tstp" > "$tmp/pivot.check"
  if [[ $goal == goal ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/pivot.check"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/pivot.check"
  fi
done

# The input inequality underwent definition elimination before splitting.
# The expansion of h(h(a)) needs two uses of the same cited definition.
cat > "$tmp/split.p" <<'INPUT'
cnf(source,axiom,h(h(a))!=b).
cnf(expand,axiom,h(X)=j(X,X)).
cnf(other,axiom,k(X)=j(X,X)).
cnf(goal,negated_conjecture,b=j(j(a,a),j(a,a))).
INPUT
awk -v path="$tmp/split.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/split.p" > "$tmp/split.tstp"
cat >> "$tmp/split.tstp" <<'PROOF'
fof(def,plain,![X]:(sP0(X) <=> X!=j(j(a,a),j(a,a))),introduced(definition,[new_symbols(definition,[sP0])])).
cnf(inst,plain,sP0(b),inference(inequality_splitting,[status(thm)],[source,expand,def])).
cnf(neg,plain,~sP0(b),inference(definition_folding,[status(thm)],[goal,def])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[inst,neg])).
PROOF
sed 's/source,expand,def/source,other,def/' "$tmp/split.tstp" > "$tmp/split-bad.tstp"
for name in split split-bad; do
  THVM_PROOFCHECK_DBG=1 timeout 12 "$checker" --check --szs "$tmp/$name.tstp" \
    > "$tmp/$name.check" 2> "$tmp/$name.log"
  if [[ $name == split ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
    grep -q 'step=inst .*verdict=VALID why=split inequality' "$tmp/$name.log"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
  fi
done
# Elimination, inequality splitting and subterm naming in one record.
# The same variable occurs at both named leaves and the source may
# specialize it only once. The middle definition names the predicate.
cat > "$tmp/mixed.p" <<'INPUT'
cnf(source,axiom,h(X)!=k(c)).
cnf(expand,axiom,h(X)=g(f(X),f(X))).
cnf(other,axiom,h2(X)=g(f(X),f(X))).
cnf(goal,negated_conjecture,g(f(a),f(a))=k(c)).
INPUT
awk -v path="$tmp/mixed.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/mixed.p" > "$tmp/mixed.tstp"
cat >> "$tmp/mixed.tstp" <<'PROOF'
fof(pred,plain,![V]:(sP0(V) <=> V!=k(c)),introduced(definition,[new_symbols(definition,[sP0])])).
cnf(first,plain,f(Y)=sF0(Y),introduced(definition,[new_symbols(definition,[sF0])])).
cnf(last,plain,g(sF0(Z),sF0(W))=sF1(W,Z),introduced(definition,[new_symbols(definition,[sF1])])).
cnf(named,plain,sP0(sF1(T,T)),inference(definition_folding,[status(thm)],[source,expand,pred,first,last])).
cnf(neg,plain,~sP0(g(f(a),f(a))),inference(definition_folding,[status(thm)],[goal,pred])).
cnf(n1,plain,~sP0(g(sF0(a),f(a))),inference(rw,[status(thm)],[neg,first])).
cnf(n2,plain,~sP0(g(sF0(a),sF0(a))),inference(rw,[status(thm)],[n1,first])).
cnf(n3,plain,~sP0(sF1(a,a)),inference(rw,[status(thm)],[n2,last])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[named,n3])).
PROOF
sed 's/sF1(T,T)/sF1(T,U)/' "$tmp/mixed.tstp" > "$tmp/unbound.tstp"
sed 's/source,expand,pred/source,other,pred/' "$tmp/mixed.tstp" > "$tmp/uncited.tstp"
sed 's/pred,first,last/pred,last/' "$tmp/mixed.tstp" > "$tmp/missing.tstp"
sed 's/V!=k(c)/V!=k(d)/' "$tmp/mixed.tstp" > "$tmp/fixed.tstp"
sed 's/sF1(T,T)/sF1(a,a)/' "$tmp/mixed.tstp" > "$tmp/ground.tstp"
for name in mixed ground unbound uncited missing fixed; do
  THVM_PROOFCHECK_DBG=1 timeout 12 "$checker" --check --szs "$tmp/$name.tstp" \
    > "$tmp/$name.check" 2> "$tmp/$name.log"
  if [[ $name == mixed || $name == ground ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
    grep -q 'step=named .*verdict=VALID why=split inequality' "$tmp/$name.log"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
    grep -Eq 'step=named .*verdict=(UNKNOWN|INVALID)' "$tmp/$name.log"
  fi
done

# One demodulator rewrites different instances on both sides of an
# equation under a guard. The guard shares a variable with both sites.
cat > "$tmp/multi.p" <<'INPUT'
cnf(src,axiom,(~active(X) | f(h(X,Y)) = f(h(Z,X)))).
cnf(rule,axiom,f(h(A,B)) = t(B,k(A))).
cnf(fact,axiom,active(a)).
cnf(deny,negated_conjecture,t(b,k(a)) != t(a,k(c))).
INPUT
awk -v path="$tmp/multi.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/multi.p" > "$tmp/multi.tstp"
cat >> "$tmp/multi.tstp" <<'PROOF'
cnf(sites,plain,(~active(U) | t(V,k(U)) = t(U,k(W))),inference(demodulation,[status(thm)],[src,rule])).
cnf(out,plain,t(b,k(a)) = t(a,k(c)),inference(resolution,[status(thm)],[sites,fact])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[out,deny])).
PROOF
sed '/^cnf(sites,/s/active(U)/active(L)/' "$tmp/multi.tstp" > "$tmp/guard.tstp"
sed '/^cnf(sites,/s/t(U,k(W))/t(R,k(W))/' "$tmp/multi.tstp" > "$tmp/cross.tstp"
sed '/^cnf(sites,/s/t(V,k(U))/t(V,p(U))/' "$tmp/multi.tstp" > "$tmp/nested.tstp"
sed '/^cnf(sites,/s/~active/active/' "$tmp/multi.tstp" > "$tmp/sign.tstp"
sed '/^cnf(sites,/s/src,rule/src,fact/' "$tmp/multi.tstp" > "$tmp/unused.tstp"
sed '/^cnf(sites,/s/src,rule/rule,src/' "$tmp/multi.tstp" > "$tmp/reverse.tstp"
for name in multi reverse guard cross nested sign unused; do
  THVM_PROOFCHECK_DBG=1 timeout 12 "$checker" --check --szs "$tmp/$name.tstp" \
    > "$tmp/$name.check" 2> "$tmp/$name.log"
  if [[ $name == multi || $name == reverse ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
    grep -q 'step=sites .*verdict=VALID' "$tmp/$name.log"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
    grep -Eq 'step=sites .*verdict=(UNKNOWN|INVALID)' "$tmp/$name.log"
  fi
done

# Function definitions name subterms of a clause; an equation may turn.
cat > "$tmp/named.p" <<'INPUT'
cnf(two,axiom,(j(k(s),s) != s | j(s,k(s)) != k(s))).
cnf(one,axiom,j(k(s),s) = s).
cnf(other,axiom,j(s,k(s)) = k(s)).
INPUT
awk -v path="$tmp/named.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/named.p" > "$tmp/named.tstp"
cat >> "$tmp/named.tstp" <<'PROOF'
cnf(d0,plain,k(s) = sF0,introduced(definition,[new_symbols(definition,[sF0])])).
cnf(d1,plain,j(sF0,s) = sF1,introduced(definition,[new_symbols(definition,[sF1])])).
cnf(d2,plain,j(s,sF0) = sF2,introduced(definition,[new_symbols(definition,[sF2])])).
cnf(fold,plain,(s != sF1 | sF0 != sF2),inference(definition_folding,[status(thm)],[two,d0,d1,d2])).
cnf(a1,plain,j(sF0,s) = s,inference(rw,[status(thm)],[one,d0])).
cnf(a2,plain,sF1 = s,inference(rw,[status(thm)],[a1,d1])).
cnf(b1,plain,j(s,sF0) = sF0,inference(rw,[status(thm)],[other,d0])).
cnf(b2,plain,sF2 = sF0,inference(rw,[status(thm)],[b1,d2])).
cnf(left,plain,sF0 != sF2,inference(resolution,[status(thm)],[fold,a2])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[left,b2])).
PROOF
sed '/^cnf(fold,/s/s != sF1/s != sF2/' "$tmp/named.tstp" > "$tmp/named-side.tstp"
sed '/^cnf(fold,/s/s != sF1/s = sF1/' "$tmp/named.tstp" > "$tmp/named-sign.tstp"
sed '/^cnf(fold,/s/d0,d1,d2/d0,d2/' "$tmp/named.tstp" > "$tmp/named-uncited.tstp"
sed '/^cnf(fold,/s/s != sF1 | //' "$tmp/named.tstp" > "$tmp/named-lost.tstp"
for name in named named-side named-sign named-uncited named-lost; do
  THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 timeout 12 "$checker" --check --szs "$tmp/$name.tstp" \
    > "$tmp/$name.check" 2> "$tmp/$name.log"
  if [[ $name == named ]]; then
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
    grep -q 'step=fold .*verdict=VALID why=subterms written' "$tmp/$name.log"
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
    grep -Eq 'step=fold .*verdict=(UNKNOWN|INVALID)' "$tmp/$name.log"
  fi
done
echo 'strict unit and multi-site rewrite replay passed'
