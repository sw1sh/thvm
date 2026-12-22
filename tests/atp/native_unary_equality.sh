#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

cat > "$d/input" <<'P'
cnf(source,axiom,Z!=u(k,V) | k=Z | X=u(V,Y) | W=u(k,T)).
cnf(deny,axiom,u(k,k)!=k).
P
cat > "$d/ok.p" <<'P'
cnf(a,axiom,Z!=u(k,V) | k=Z | X=u(V,Y) | W=u(k,T),file('input',source)).
cnf(b,plain,k=u(k,V) | X=u(V,Y) | W=u(k,T),inference(equality_resolution_with_deletion,[status(thm)],[a])).
cnf(c,plain,k=u(k,V) | X=u(V,Y),inference(factoring,[status(thm)],[b])).
cnf(d,plain,u(k,k)=A | A!=k,inference(equality_factoring,[status(thm)],[c])).
cnf(e,plain,u(k,k)=k,inference(equality_resolution_with_deletion,[status(thm)],[d])).
cnf(n,axiom,u(k,k)!=k,file('input',deny)).
cnf(contradiction,plain,$false,inference(resolution,[status(thm)],[e,n])).
P
sed '/^cnf(d,/s/u(k,k)=A | A!=k/k!=A | A=u(k,k)/' "$d/ok.p" > "$d/flip.p"
sed '/^cnf(b,/s/k=u(k,V)/k=u(V,V)/' "$d/ok.p" > "$d/deletion.p"
sed '/^cnf(c,/s/k=u(k,V)/k=u(V,V)/' "$d/ok.p" > "$d/factor.p"
sed '/^cnf(d,/s/A!=k/A!=A/' "$d/ok.p" > "$d/residual.p"
sed '/^cnf(e,/s/u(k,k)=k/u(X,k)=k/' "$d/ok.p" > "$d/unbound.p"
sed '/^cnf(d,/s/equality_factoring/unrecognized_factor/' "$d/ok.p" > "$d/name.p"
sed '/^cnf(c,/s/\[b\]/[missing]/' "$d/ok.p" > "$d/missing.p"

check() {
  local mode=$1 input=$2 want=$3 log="$d/$1-$2.log"
  THVM_PROOFCHECK_STRICT=$mode timeout 13 "$checker" --check --szs "$d/$input.p" > "$log" 2>&1
  grep -Eq "^% SZS status ($want) " "$log" || { tail -10 "$log"; exit 1; }
  if [[ $want == VerifiedGood ]]; then
    grep -q '^PCDBG loaded steps=7 skipped=0 nprob=2$' "$log"
    test "$(grep -c 'verdict=VALID ' "$log")" = 7
    test "$(grep -c 'verdict=VALID why=matched unary clause' "$log")" = 4
  fi
}
for mode in 1 native; do
  check "$mode" ok VerifiedGood
  check "$mode" flip VerifiedGood
  for input in deletion factor residual unbound missing; do
    check "$mode" "$input" 'Unknown|VerifiedBad'
  done
done
check native name Unknown

# Close independently to read the verdict on just the middle edge. A
# missing match must still use the ordinary entailment checker.
edge() {
  local name=$1 want=$2 rule=$3 parent=$4 child=$5 mode log
  printf '%s\n' "cnf(premise,axiom,$parent)." 'cnf(pos,axiom,stop(a)).' \
    'cnf(neg,axiom,~stop(a)).' > "$d/$name.input"
  cat > "$d/$name.p" <<P
cnf(src,axiom,$parent,file('$name.input',premise)).
cnf(mid,plain,$child,inference($rule,[status(thm)],[src])).
cnf(pos,axiom,stop(a),file('$name.input',pos)).
cnf(neg,axiom,~stop(a),file('$name.input',neg)).
cnf(close,plain,\$false,inference(resolution,[status(thm)],[pos,neg])).
P
  for mode in 1 native; do
    log="$d/$mode-$name.log"
    THVM_PROOFCHECK_STRICT=$mode THVM_PROOFCHECK_CAP=1 timeout 13 "$checker" \
      --check --szs "$d/$name.p" > "$log" 2>&1
    grep -q '^PCDBG loaded steps=5 skipped=0 nprob=3$' "$log"
    if [[ $want == hit ]]; then
      grep -q '^PCDBG step=mid .*verdict=VALID why=matched unary clause' "$log"
      grep -q '^% SZS status VerifiedGood ' "$log"
    else
      grep -Eq '^PCDBG step=mid .*verdict=(UNKNOWN|INVALID) ' "$log"
      grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$log"
    fi
  done
}

drop=equality_resolution_with_deletion
edge local hit "$drop" 'Z!=g(V) | h(Z,V,V)' 'h(g(Z),Z,Z)'
edge reverse hit "$drop" 'h(Z,V,V) | g(V)!=Z' 'h(g(U),U,U)'
edge signed hit "$drop" 'Z!=g(V) | a!=Z' 'g(U)!=a'
edge repeat miss "$drop" 'Z!=g(V) | h(Z,V,V)' 'h(g(Z),Z,A)'
edge cycle miss "$drop" 'Z!=g(Z) | h(Z)' 'h(g(Z))'
edge parallel hit "$drop" 'X!=Y | r(X,W) | Z!=W | p(Y,Z)' 'r(A,B) | p(A,B)'
edge backwards hit "$drop" 'X!=Y | Y!=Z | p(Z)' 'p(W)'
edge chained hit "$drop" 'X!=Y | Y!=g(Z) | p(X,Z)' 'p(g(U),U)'
edge multi_swap hit "$drop" 'a!=Y | f(Z)=X | p(Y,Z) | X!=h(Y)' 'h(a)=f(W) | p(a,W)'
edge split miss "$drop" 'X!=Y | r(X,W) | Z!=W | p(Y,Z)' 'r(A,B) | p(B,B)'
edge branch miss "$drop" 'X!=Y | Y!=Z | p(X,Z)' 'p(U,V)'
edge wrong_sign miss "$drop" 'X!=Y | r(X,W) | Z=W | p(Y,Z)' 'r(A,B) | p(A,B)'
edge unification_cycle miss "$drop" 'X!=Y | Y!=g(X) | p(X)' 'p(f(B))'
edge false_ground hit equality_resolution 'a!=a | p(b)' 'p(b)'
edge false_nested hit equality_resolution 'p(X,Y) | f(h(X),Y)!=f(h(X),Y)' 'p(V,W)'
edge resolve_inst hit equality_resolution 'p(X,Y) | X!=f(Y)' 'p(f(T),T)'
edge nested hit equality_resolution 'p(X,Y) | f(h(X),Y)!=f(h(Z),g(W))' 'p(V,g(A))'
edge nested_link hit equality_resolution 'p(X,Y) | f(X)!=f(Y)' 'p(V,V)'
edge nested_wrong miss equality_resolution 'p(X,Y) | f(X)!=f(Y)' 'p(V,W)'
edge nested_cycle miss equality_resolution 'p(X,Y) | f(X,Y)!=f(g(Y),X)' 'p(V,W)'
edge later hit "$drop" 'p(Z) | X!=h(Y) | f(Z)!=f(Y)' 'p(V)'
edge propagation hit "$drop" 'p(X,Y) | h(X,Y)!=h(g(U),U) | f(U)!=f(Z)' 'p(g(V),V)'
edge inconsistent miss "$drop" 'p(X,Y) | h(X,Y)!=h(g(U),U) | f(U)!=f(Z)' 'p(g(V),W)'
edge dropped hit "$drop" 'p(Z) | X!=h(Y) | f(Y)!=f(Z)' 'p(V)'
edge dropped_const miss "$drop" 'p(Z) | X!=h(Y) | f(Y)!=f(Z) | X!=g(Y)' 'p(V)'
edge wrong_ground miss equality_resolution 'a!=b | p(b)' 'p(b)'
edge wrong_link miss equality_resolution 'p(X,Y) | X!=f(Y)' 'p(f(U),V)'
edge merge hit factoring 'p(X,U) | s(U) | p(Y,U)' 'p(V,W) | s(W)'
edge mirror_merge hit factoring 'a=X | X=a' 'V=a'
edge shared miss factoring 'p(X,U) | s(U) | p(Y,U)' 'p(V,W) | s(A)'
edge cyclic miss factoring 'p(X) | p(f(X))' 'p(X)'
edge multi_merge hit factoring 'r(X,Y)|r(Y,Z)|r(Z,a)|r(a,a)' 'r(a,a)|r(X,a)'
edge repeated miss factoring 'r(X,Y)|r(Y,Z)|r(Z,a)|r(a,a)' 'r(a,a)|r(X,b)'
edge eq_shrink hit equality_resolution 'f(X,Y)!=f(a,b)|r(X,Y)|b=X|r(a,b)' 'r(a,b)|a=b'
edge eq_other miss equality_resolution 'f(X,Y)!=f(a,b)|r(X,Y)|b=X|r(a,b)' 'r(a,b)|a=c'
edge mirror hit equality_factoring 'b=f(U) | f(U)=a' 'b!=a | a=f(V)'
edge absent miss equality_factoring 'f(U)=a | f(U)=b' 'f(V)=a'
edge changed miss equality_factoring 'f(U)=a | f(U)=c' 'f(V)=a | a!=b'
edge different miss equality_factoring 'f(U)=a | g(U)=b' 'a=f(Z) | b!=a'
edge occurs miss equality_factoring 'f(U)=a | f(g(U))=b' 'a=f(Z) | b!=a'
parent='X=Y | ~q(Z,c) | s(Z,X)=Z | r(Y,Z)'
edge context hit equality_factoring "$parent" 'U!=V | ~q(U,c) | s(U,V)=V | r(s(U,V),U)'
edge context_mirror hit equality_factoring "$parent" 'r(s(U,V),U) | V=s(U,V) | V!=U | ~q(U,c)'
edge context_changed miss equality_factoring "$parent" 'U!=V | ~q(U,c) | s(U,V)=V | r(U,U)'
edge context_lost miss equality_factoring "$parent" 'U!=V | s(U,V)=V | r(s(U,V),U)'
edge context_bound miss equality_factoring "$parent" 'c!=V | ~q(U,c) | s(U,V)=V | r(s(U,V),U)'
echo 'unary clause replay passed'
