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
echo 'strict unit rewrite replay passed'
