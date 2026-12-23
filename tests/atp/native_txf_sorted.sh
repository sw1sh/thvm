#!/usr/bin/env bash
# Usage: bash native_txf_sorted.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
set -euo pipefail
checker=${1:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=5 THVM_PROOFCHECK_DBG=1
# The mutations are for this profile. The general step checker accepts those
# that change only an annotation.
export THVM_PROOFCHECK_STEPS=0

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
  if [[ $status == VerifiedGood ]]; then
    grep -Fq 'typed sorted clauses verified:' "$log"
  fi
}

sample() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" VerifiedGood
}

reject() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  local src=$stage/base dest=$stage/$1.p
  if [[ $# == 3 ]]; then
    src=$stage/original
    dest=$stage/input
  fi
  sed "$2" "$src" > "$dest"
  if cmp -s "$src" "$dest"; then
    echo "Missing proof mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

cat > "$stage/original" <<'INPUT'
tff(s_type,type,s: $tType).
tff(a_type,type,a: s).
tff(b_type,type,b: s).
tff(p_type,type,p: s > $o).
tff(q_type,type,q: s > $o).
tff(boolean,axiom,(! [B:$o] : (~ ~ (B) => (B)))).
tff(unused,axiom,(! [X:s] : (p(X) => ~ ! [Y:s] : (X != Y)))).
tff(imp,axiom,(! [X:s] : (p(X) => q(X)))).
tff(fact,axiom,p(a)).
tff(goal,conjecture,q(a)).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(ax,axiom,(! [V:s] : (p(V) => q(V))),file('input',imp)).
tff(rule,plain,(! [T:s] : (~ p(T) | q(T))),inference(cnf_transformation,[status(thm)],[ax])).
tff(pos,axiom,p(a),file('input',fact)).
tff(uc,plain,p(a),inference(cnf_transformation,[status(thm)],[pos])).
tff(res,plain,q(a),inference(resolution,[status(thm)],[rule,uc])).
tff(conj,conjecture,q(a),file('input',goal)).
tff(negative,negated_conjecture,~ q(a),inference(negated_conjecture,[status(cth)],[conj])).
tff(normal,plain,~ q(a),inference(nnf_transformation,[status(thm)],[negative])).
tff(sk,plain,~ q(a),inference(skolemisation,[status(esa)],[normal])).
tff(nc,plain,~ q(a),inference(cnf_transformation,[status(esa)],[sk])).
tff(end,plain,$false,inference(resolution,[status(thm)],[nc,res])).
% SZS output end Proof for input
PROOF
sample synthetic
reject wrong_input '/^tff(fact,/s/p(a)/p(b)/' input
reject wrong_relation '/^tff(imp,/s/q(X)/p(X)/' input
reject wrong_goal '/^tff(goal,/s/q(a)/q(b)/' input
reject unknown_unused '/^tff(unused,/s/p(X)/unknown(X)/' input
reject wrong_unused_sort '/^tff(unused,/s/Y:s/Y:$int/' input
reject free_unused '/^tff(unused,/s/X != Y/X != Z/' input
reject captured_unused '/^tff(unused,/s/Y:s/X:s/' input
reject false_boolean '/^tff(boolean,/s/~ ~ (B)/~ (B)/' input
reject wrong_boolean_sort '/^tff(boolean,/s/B:\$o/B:s/' input
reject free_boolean '/^tff(boolean,/s/=> (B)/=> (C)/' input
reject boolean_as_term '/^tff(fact,/s/p(a)/p($true)/' input
reject missing_decl '/^tff(q_type,/d' input
reject missing_sort '/^tff(s_type,/d' input
reject duplicate_decl '/^tff(b_type,/s/b: s/a: s/' input
reject duplicate_label '/^tff(b_type,/s/b_type/a_type/' input
reject bad_unused_decl '/^tff(b_type,/s/b: s/b: other/' input
reject wrong_domain '/^tff(p_type,/s/p: s/p: $o/' input
reject wrong_range '/^tff(q_type,/s/\$o/s/' input
reject wrong_arity '/^tff(q_type,/s/q: s/q: (s * s)/' input
reject wrong_tag 's/,imp))/,fact))/'
reject wrong_role 's/pos,axiom/pos,conjecture/'
reject cited_boolean 's/,fact))/,boolean))/'
reject unknown_rule 's/nnf_transformation/unknown/'
reject wrong_status 's/status(cth)/status(thm)/'
reject wrong_cnf_status '/^tff(rule,/s/status(thm)/status(esa)/'
reject wrong_polarity '/^tff(rule,/s/~ p(T)/p(T)/'
reject bad_variable '/^tff(rule,/s/q(T)/q(Z)/'
reject changed_type '/^tff(rule,/s/T:s/T:$o/'
reject dropped_literal '/^tff(rule,/s/~ p(T) | //'
reject weakened '/^tff(rule,/s/| q(T)/| q(T) | q(T)/'
reject wrong_residual '/^tff(res,/s/q(a)/q(b)/'
reject bad_negation '/^tff(negative,/s/~ q(a)/q(a)/'
reject wrong_skolem '/^tff(sk,/s/q(a)/q(b)/'
reject wrong_projection '/^tff(nc,/s/q(a)/q(b)/'
reject bogus_intro '/^tff(sk,/s/status(esa)/status(esa),new_symbols(skolem,[s])/'
reject unknown_parent 's/\[rule,uc\]/[rule,missing]/'
reject before_parent 's/\[rule,uc\]/[rule,nc]/'
reject duplicate_record 's/tff(res,/tff(uc,/'
reject two_premises 's/\[rule,uc\]/[rule,uc,ax]/'
reject raw_parent 's/\[rule,uc\]/[rule,pos]/'
reject conjecture_parent 's/\[nc,res\]/[nc,conj]/'
reject bad_terminal 's/\[nc,res\]/[nc,uc]/'
reject same_terminal 's/\[nc,res\]/[res,res]/'
reject false_terminal 's/\$false/$true/'
reject extra_info '/^tff(end,/s/))\.$/),[status(thm)])./'
reject missing_end '/^tff(end,/d'

if [[ $# -ge 2 ]]; then
  for id in NUM655_8 NUM695_8 NUM757_8 NUM785_8 NUM787_8; do
    cp "$2/$id/input" "$stage/original"
    cp "$2/$id/proof.p" "$stage/base"
    sample "$id"
    reject "$id-boolean" 's/~ ~ (Xa)/~ (Xa)/' input
    reject "$id-early" 's/negated_conjecture, \[status(cth)\]/unknown, [status(cth)]/'
    case $id in
      NUM655_8)
        reject changed_demod '/^tff(p8,/s/x != x/x != y/'
        reject changed_demod_side '/^tff(p8,/s/x != x/y != x/'
        reject wrong_equality '/^tff(p5,/s/x = y/x = x/'
        reject bad_equality_close '/^tff(p9,/s/\[p8\]/[c3]/'
        reject wrong_eq_sign '/^tff(p8,/s/x != x/x = x/'
        ;;
      NUM695_8)
        reject wrong_superpose '/^tff(p5,/s/suc(X0)/X0/'
        reject wrong_context '/^tff(p5,/s/,n_1)/,x)/'
        reject wrong_equation '/^tff(c3,/s/pl(n_1,X0)/pl(X0,n_1)/'
        reject wrong_source_side '/^tff(c2,/s/),X0)/),X1)/'
        reject unused_binding 's/Xx_0: nat/Xx_0: missing/' input
        ;;
      NUM757_8)
        reject free_residual '/^tff(p14,/s/pf(y,X0)/pf(y,X1)/'
        reject mismatched_residual '/^tff(p14,/s/pf(y,X0)/pf(y,z)/'
        reject altered_substitution '/^tff(p12,/s/eq(x,y)/eq(y,x)/'
        reject bad_conjunct '/^tff(c2,/s/lessf(X0,X1)/eq(X0,X1)/'
        reject wrong_clause_status '/^tff(c0,/s/status(esa)/status(thm)/'
        ;;
      NUM785_8)
        reject bad_conjunct785 '/^tff(c1,/s/more(X0,X1)/less(X0,X1)/'
        reject duplicated_binding '/^tff(c2,/s/X1:rat/X0:rat/'
        reject failed_pivot '/^tff(p6,/s/\[c2, c4\]/[c1, c4]/'
        ;;
      NUM787_8)
        reject changed_projection '/^tff(c3,/s/is(x0,y0)/more(x0,y0)/'
        reject dropped_side '/^tff(p4,/s/is(x0,y0) | //'
        reject changed_cnf '/^tff(c1,/s/is(X0,X1)/is(X1,X0)/'
        ;;
    esac
  done
fi
echo 'Single-sort typed clauses and refusal controls passed'
