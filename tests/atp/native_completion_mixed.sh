#!/usr/bin/env bash
# A mixed Horn encoding needs a proof that a singleton cannot be a model.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=2 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 16 "$checker" --check --szs proof > status 2> log
    grep -Eq "^% SZS status ($1) " status || { tail -14 log; cat status; exit 1; }
  done
}
reject() {
  sed "$1" good > proof
  if cmp -s good proof; then echo 'mutation missed' >&2; exit 1; fi
  check 'Unknown|VerifiedBad'
}

cat > facts.ax <<'EOF'
cnf(cond,axiom,(f(X)=X | ~p(X))).
cnf(intro,axiom,(X!=a | p(X))).
cnf(symmetry,axiom,g(X,g(Y,Z))=g(g(X,Y),Z)).
cnf(positive,hypothesis,p(a)).
EOF
cat > input <<'EOF'
include('facts.ax').
cnf(negative,negated_conjecture,~p(f(a))).
EOF
cat > good <<'EOF'
cnf(given,hypothesis,p(a),file('input',positive)).
fof(nn,plain,p(a),inference(nnf_transformation,[status(thm)],[given])).
cnf(pc,plain,p(a),inference(cnf_transformation,[status(esa)],[nn])).
cnf(fact,axiom,p(a)=true,inference(equality_encoding,[status(esa)],[pc])).
cnf(rule,axiom,(f(X)=X | ~p(X)),file('input',cond)).
fof(rn,plain,! [A] : (f(A)=A | ~p(A)),inference(nnf_transformation,[status(thm)],[rule])).
cnf(rc,plain,(f(B)=B | ~p(B)),inference(cnf_transformation,[status(esa)],[rn])).
cnf(enc,plain,ifeq(p(Y),true,f(Y),Y)=Y,inference(equality_encoding,[status(esa)],[rc])).
cnf(other,axiom,(X!=a | p(X)),file('input',intro)).
cnf(assoc,axiom,g(X,g(Y,Z))=g(g(X,Y),Z),file('input',symmetry)).
fof(sn,plain,! [A,B,C] : (g(A,g(B,C))=g(g(A,B),C)),inference(nnf_transformation,[status(thm)],[assoc])).
cnf(sc,plain,g(X,g(Y,Z))=g(g(X,Y),Z),inference(cnf_transformation,[status(esa)],[sn])).
cnf(se,plain,g(g(Z,Y),X)=g(Z,g(Y,X)),inference(equality_encoding,[status(esa)],[sc])).
fof(on,plain,! [A] : (A!=a | p(A)),inference(nnf_transformation,[status(thm)],[other])).
cnf(oc,plain,(Z!=a | p(Z)),inference(cnf_transformation,[status(esa)],[on])).
cnf(oe,plain,ifeq(V,a,p(V),true)=true,inference(equality_encoding,[status(esa)],[oc])).
cnf(helper,plain,ifeq(A,A,B,C)=B,introduced(definition)).
cnf(first,plain,ifeq(true,true,f(a),a)=a,inference(rw,[status(thm)],[enc,fact])).
cnf(next,plain,f(a)=a,inference(rw,[status(thm)],[first,helper])).
cnf(denial,negated_conjecture,~p(f(a)),file('input',negative)).
fof(dn,plain,~p(f(a)),inference(nnf_transformation,[status(thm)],[denial])).
cnf(dc,plain,~p(f(a)),inference(cnf_transformation,[status(esa)],[dn])).
cnf(goal,negated_conjecture,p(f(a))!=true,inference(equality_encoding,[status(esa)],[dc])).
cnf(mid,plain,p(a)!=true,inference(rw,[status(thm)],[goal,next])).
cnf(same,plain,true!=true,inference(rw,[status(thm)],[mid,fact])).
cnf(end,plain,$false,inference(trivial_inequality_removal,[status(thm)],[same])).
EOF
cp good proof
check VerifiedGood
grep -q 'checked completion extension' log
sed -n '2p' input >> facts.ax
cp facts.ax input
check VerifiedGood
reject '/^cnf(enc,/s/p(Y),true/p(Z),true/'
reject '/^cnf(enc,/s/,Y)=Y/,true)=Y/'
reject '/^cnf(oe,/s/ifeq(V,a/ifeq(V,V/'
reject '/^cnf(se,/s/g(Y,X)/g(X,Y)/'
reject '/^cnf(oe,/s/p(V)/p(a)/'
reject '/^cnf(goal,/s/!=true/!=other/'
reject '/^cnf(same,/s/true!=true/a!=a/'
reject '/^cnf(helper,/s/=B/=C/'
reject '/^cnf(oe,/s/,true)=true/,a)=true/'
cp good proof
for collision in 'p(a)=b' 'q(p(a))' 'r(ifeq(a,a,a,a))' 'q(true)' 'p(a,b)';do
  cp facts.ax input
  echo "cnf(added,axiom,$collision)." >> input
  check 'Unknown|VerifiedBad'
done

# A singleton with p true and q false satisfies the original. Mapping
# both predicates into that domain would produce a false refutation.
cat > input <<'EOF'
cnf(positive,hypothesis,p(a)).
cnf(cond,axiom,(f(X)=X | ~p(X))).
cnf(all,axiom,X=Y).
cnf(negative,negated_conjecture,~q(a)).
EOF
sed '/^cnf(other,/,/^cnf(oe,/d; /^cnf(denial,/,$d' good > proof
cat >> proof <<'EOF'
cnf(e,axiom,X=Y,file('input',all)).
fof(en,plain,! [X,Y] : (X=Y),inference(nnf_transformation,[status(thm)],[e])).
cnf(ec,plain,X=Y,inference(cnf_transformation,[status(esa)],[en])).
cnf(collapse,plain,X=Y,inference(equality_encoding,[status(esa)],[ec])).
cnf(denial,negated_conjecture,~q(a),file('input',negative)).
fof(dn,plain,~q(a),inference(nnf_transformation,[status(thm)],[denial])).
cnf(dc,plain,~q(a),inference(cnf_transformation,[status(esa)],[dn])).
cnf(goal,negated_conjecture,q(a)!=true,inference(equality_encoding,[status(esa)],[dc])).
cnf(same,plain,true!=true,inference(rw,[status(thm)],[goal,collapse])).
cnf(end,plain,$false,inference(trivial_inequality_removal,[status(thm)],[same])).
EOF
check 'Unknown|VerifiedBad'
if grep -q 'checked completion extension' log;then exit 1;fi
echo 'Mixed Horn encoding, guard checks and singleton countermodel passed'
