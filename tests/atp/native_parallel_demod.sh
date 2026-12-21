#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

cat > "$d/input" <<'P'
cnf(id,axiom,f(X,X)=X).
cnf(goal,negated_conjecture,g(f(a,a),f(b,b))!=g(a,b)).
P
cat > "$d/ok.p" <<'P'
cnf(r,axiom,f(X,X)=X,file('input',id)).
cnf(t,negated_conjecture,g(f(a,a),f(b,b))!=g(a,b),file('input',goal)).
cnf(mid,plain,g(a,b)!=g(a,b),inference(demodulation,[status(thm)],[t,r])).
cnf(done,plain,$false,inference(equality_resolution,[status(thm)],[mid])).
P
sed '/^cnf(mid,/s/\[t,r\]/[t]/' "$d/ok.p" > "$d/drop.p"
sed '/^cnf(mid,/s/\[t,r\]/[t,missing]/' "$d/ok.p" > "$d/missing.p"
sed '/^cnf(mid,/s/demodulation/new_rule/' "$d/ok.p" > "$d/name.p"

check() {
  local mode=$1 name=$2 expect=$3 log="$d/$1-$2.log"
  THVM_PROOFCHECK_STRICT=$mode timeout 13 "$checker" --check --szs "$d/$name.p" > "$log" 2>&1
  if [[ $expect == hit ]]; then
    grep -q '^% SZS status VerifiedGood ' "$log"
    grep -q '^PCDBG step=mid .*verdict=VALID ' "$log" || {
      tail -10 "$log"
      exit 1
    }
  else
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$log" || { tail -10 "$log"; exit 1; }
  fi
}
for mode in 1 native; do
  check "$mode" ok hit
  grep -q '^PCDBG loaded steps=4 skipped=0 nprob=2$' "$d/$mode-ok.log"
  check "$mode" drop miss
  check "$mode" missing miss
done
check native name miss

# Independent closure leaves the middle inference as the only test.
edge() {
  local name=$1 expect=$2 rule=$3 target=$4 child=$5 mode
  printf '%s\n' "cnf(eq,axiom,$rule)." "cnf(target,axiom,$target)." \
    'cnf(pos,axiom,stop(a)).' 'cnf(neg,axiom,~stop(a)).' > "$d/$name.input"
  cat > "$d/$name.p" <<P
cnf(r,axiom,$rule,file('$name.input',eq)).
cnf(t,axiom,$target,file('$name.input',target)).
cnf(mid,plain,$child,inference(demodulation,[status(thm)],[r,t])).
cnf(pos,axiom,stop(a),file('$name.input',pos)).
cnf(neg,axiom,~stop(a),file('$name.input',neg)).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[pos,neg])).
P
  for mode in 1 native; do
    THVM_PROOFCHECK_CAP=1 check "$mode" "$name" "$expect"
    grep -q '^PCDBG loaded steps=6 skipped=0 nprob=4$' "$d/$mode-$name.log"
  done
}

edge nested hit 'X=f(X,X)' 'h(f(f(V,V),f(V,V)),f(U,U))=j(U,V)' 'j(A,B)=h(f(B,B),A)'
edge both hit 'f(X,Y)=g(Y,X)' 'h(f(A,B),f(C,B))!=f(A,B)' 'h(g(V,U),g(V,W))!=g(V,U)'
edge apart hit 'f(X,X)=h(X)' 'g(f(a,a),f(b,b))=j(X)' 'g(h(a),h(b))=j(A)'
edge guarded hit 'f(X,X)=X | s' 'g(f(V,V),f(U,U))=c | ~t' 'c=g(B,A) | ~t | s'
edge repeated miss 'f(X,X)=X' 'g(f(a,a),f(a,b))=c' 'g(a,b)=c'
edge capture miss 'f(X,X)=X' 'g(f(V,V),f(U,U))=j(U,V)' 'g(A,B)=j(A,B)'
edge residual miss 'f(X,X)=X' 'g(f(V,V),f(U,U))=j(U,V)' 'g(A,B)=j(B,C)'
edge sign miss 'f(X,X)=X' 'g(f(a,a),f(b,b))=c' 'g(a,b)!=c'
edge negative miss 'f(X,X)!=X' 'g(f(a,a),f(b,b))=c' 'g(a,b)=c'
edge rule_guard miss 'f(X,X)=X | s' 'g(f(a,a),f(b,b))=c | ~t' 'g(a,b)=c | ~t'
edge target_guard miss 'f(X,X)=X | s' 'g(f(a,a),f(b,b))=c | ~t' 'g(a,b)=c | s'
edge flip_guard miss 'f(X,X)=X | s' 'g(f(a,a),f(b,b))=c | ~t' 'g(a,b)=c | ~s | ~t'
echo 'parallel demodulation replay passed'
