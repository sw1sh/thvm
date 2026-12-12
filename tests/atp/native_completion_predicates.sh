#!/usr/bin/env bash
# Native replay of the conditionals, without external ATP or trusted leaves.
# Optional second argument is a directory containing LCL093-1 input.p and proof.p.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
sample=${2:-}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13

check() {
  local key=$1 status=$2
  timeout 18 "$checker" --check --szs "$stage/$key.p" > "$stage/$key.log" 2>&1
  grep -Eq "^% SZS status ($status) " "$stage/$key.log" || { tail -12 "$stage/$key.log"; exit 1; }
}

accept() {
  check proof VerifiedGood
  grep -Fq "loaded steps=$1 skipped=0 nprob=3" "$stage/proof.log"
  [[ $(grep -c 'verdict=VALID' "$stage/proof.log") == "$1" ]]
  [[ $(grep -c 'why=checked completion extension' "$stage/proof.log") == 4 ]]
}

reject() {
  local file=${3:-proof.p}
  sed "$2" "$stage/$file" > "$stage/edited"
  if cmp -s "$stage/edited" "$stage/$file"; then
    echo "$1 edit missed" >&2
    exit 1
  fi
  if [[ "$file" == proof.p ]]; then
    mv "$stage/edited" "$stage/$1.p"
    check "$1" 'Unknown|VerifiedBad'
  else
    mv "$stage/$file" "$stage/saved"
    mv "$stage/edited" "$stage/$file"
    cp "$stage/proof.p" "$stage/$1.p"
    check "$1" 'Unknown|VerifiedBad'
    mv "$stage/saved" "$stage/$file"
  fi
}

cat > "$stage/input" <<'EOF'
cnf(rule,axiom,(~p(X) | q(f(X)))).
cnf(fact,axiom,p(a)).
cnf(deny,negated_conjecture,~q(f(a))).
EOF
cat > "$stage/proof.p" <<'EOF'
% SZS output start Proof for input
cnf(h,axiom,(~p(X) | q(f(X))),file('input',rule)).
fof(hn,plain,! [A] : (~p(A) | q(f(A))),inference(nnf_transformation,[status(thm)],[h])).
cnf(hc,plain,(~p(W) | q(f(W))),inference(cnf_transformation,[status(esa)],[hn])).
cnf(encoded,plain,ifeq(p(Y),true,q(f(Y)),true) = true,inference(equality_encoding,[status(esa)],[hc])).
cnf(a,axiom,p(a),file('input',fact)).
fof(an,plain,p(a),inference(nnf_transformation,[status(thm)],[a])).
cnf(ac,plain,p(a),inference(cnf_transformation,[status(esa)],[an])).
cnf(fact,plain,p(a) = true,inference(equality_encoding,[status(esa)],[ac])).
cnf(helper,plain,ifeq(P,P,Q,R) = Q,introduced(definition)).
cnf(first,plain,ifeq(true,true,q(f(a)),true) = true,inference(rw,[status(thm)],[encoded,fact])).
cnf(last,plain,q(f(a)) = true,inference(rw,[status(thm)],[first,helper])).
cnf(g,negated_conjecture,~q(f(a)),file('input',deny)).
fof(gn,plain,~q(f(a)),inference(nnf_transformation,[status(thm)],[g])).
cnf(gc,plain,~q(f(a)),inference(cnf_transformation,[status(esa)],[gn])).
cnf(goal,negated_conjecture,q(f(a)) != true,inference(equality_encoding,[status(esa)],[gc])).
cnf(done,plain,true != true,inference(rw,[status(thm)],[goal,last])).
cnf(end,plain,$false,inference(trivial_inequality_removal,[status(thm)],[done])).
% SZS output end Proof for input
EOF
accept 17
# The cited parents already conflict. Entailment alone would permit an
# arbitrary new reflexive disequality or an irrelevant second premise.
reject smuggled '/^cnf(done,/s/true != true/other != other/'
reject goal_cp '/^cnf(done,/s/inference(rw/inference(cp/'
reject unused '/^cnf(goal,/a\
cnf(noop,plain,q(f(a)) != true,inference(rw,[status(thm)],[goal,fact])).
'
# In either direction one application of the cited equation suffices.
sed '/^cnf(done,/s/true != true/q(f(a)) != q(f(a))/' "$stage/proof.p" > "$stage/reverse.p"
check reverse VerifiedGood
reject bind '/^cnf(encoded,/s/q(f(Y))/q(f(Z))/'
reject cond '/^cnf(encoded,/s/p(Y),true/p(Y),other/'
reject rhs '/^cnf(encoded,/s/= true/= p(Y)/'
reject otherwise '/^cnf(encoded,/s/)),true/)),q(Y)/'
reject swap '/^cnf(encoded,/s/ifeq(p(Y),true,q(f(Y))/ifeq(q(f(Y)),true,p(Y)/'
reject positive '/^cnf(fact,/s/p(a) =/p(a) !=/'
reject negative '/^cnf(goal,/s/ != / = /'
reject wronggoal '/^cnf(goal,/s/q(f(a))/p(a)/'
reject wrongrole '/^cnf(goal,/s/negated_conjecture/plain/'
reject wrongsource '/^cnf(encoded,/s/\[hc\]/[ac]/'
reject rewrite '/^cnf(first,/s/\[encoded,fact\]/[encoded,a]/'
reject helper '/^cnf(helper,/s/= Q/= R/'
reject missing '/^cnf(helper,/d'
reject extra '/^cnf(helper,/p'
reject altered '/^cnf(fact,/s/p(a)/p(b)/' input
reject collision '/^cnf(fact,/a\
cnf(other,axiom,s(true)).
' input
reject fun_collision '/^cnf(fact,/a\
cnf(other,axiom,s(p(a))).
' input
reject arity '/^cnf(fact,/a\
cnf(other,axiom,p(a,a)).
' input
reject iff_collision '/^cnf(fact,/a\
cnf(other,axiom,s(ifeq(a,a,a,a))).
' input
reject mixed '/^cnf(fact,/a\
cnf(other,axiom,a = f(a)).
' input
if [[ -n "$sample" ]]; then
  cp "$sample/"{input.p,proof.p} "$stage"
  accept 261
  reject invented_goal '/^cnf(g0_0,/s/true != true/other != other/'
  reject second_guard '/^cnf(t1,/s/ifeq(is_a_theorem(X1)/ifeq(is_a_theorem(X2)/'
  reject guard_head '/^cnf(t1,/s/true,is_a_theorem(X2)/true,is_a_theorem(X1)/'
  reject second_else '/^cnf(t1,/s/X2),true)/X2),a)/'
  reject changed_cp '/^cnf(t6,/s/\[t4, t5\]/[t3, t5]/'
  reject cited_goal '/is_a_theorem(implies(implies(a,b)/s/implies(a,c)/implies(c,a)/' input.p
fi
echo 'strict predicate Horn completion replay and controls passed'
