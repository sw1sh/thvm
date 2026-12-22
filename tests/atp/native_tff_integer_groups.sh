#!/usr/bin/env bash
# Usage: bash native_tff_integer_groups.sh [CHECKER [SAVED_REPLAY_DIRECTORY]]
set -euo pipefail
checker=${1:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=5 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
}

sample() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" VerifiedGood
  grep -Fq "typed step=$2 rule=resolution verdict=VALID" "$stage/$1.check"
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
tff(b_type,type,b: $int).
tff(k_type,type,k: $int > $int).
tff(goal,conjecture,((! [T:$int] : $greater(k(T),T)) => ($less(2,b) => $less(3,k($sum(b,1)))))).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start,conjecture,(~ (! [T:$int] : $less(T,k(T))) | (~ $less(2,b) | $less(3,k($sum(b,1))))),file('input',goal)).
tff(negative,negated_conjecture,~ (~ (! [T:$int] : $less(T,k(T))) | (~ $less(2,b) | $less(3,k($sum(b,1))))),inference(negated_conjecture,[status(cth)],[start])).
tff(sk,plain,((! [T:$int] : $less(T,k(T))) & ($less(2,b) & ~ $less(3,k($sum(b,1))))),inference(skolemize,[status(thm)],[negative])).
tff(inst,plain,(($less(b,k(b)) & $less($sum(b,1),k($sum(b,1)))) & ($less(2,b) & ~ $less(3,k($sum(b,1))))),inference(instantiation,[status(thm)],[sk])).
tff(lemma,plain,(~ $less($sum(b,1),k($sum(b,1))) | ~ $less(2,b) | $less(3,k($sum(b,1)))),introduced(tautology,[arithmetic_lemma,certificate([cut(c1,[h1:1],1),cut(c2,[h2:1],1),sum([c1:1,c2:1,h3:1],-2)])])).
tff(unit1,plain,~ $less(3,k($sum(b,1))),inference(clausify,[status(thm)],[inst])).
tff(first,plain,(~ $less($sum(b,1),k($sum(b,1))) | ~ $less(2,b)),inference(resolution,[status(thm)],[lemma,unit1])).
tff(unit2,plain,$less(2,b),inference(clausify,[status(thm)],[inst])).
tff(second,plain,~ $less($sum(b,1),k($sum(b,1))),inference(resolution,[status(thm)],[first,unit2])).
tff(unit3,plain,$less($sum(b,1),k($sum(b,1))),inference(clausify,[status(thm)],[inst])).
tff(end,plain,$false,inference(resolution,[status(thm)],[second,unit3])).
% SZS output end Proof for input
PROOF
sample synthetic end
reject reversed 's/\$greater(k(T),T)/$greater(T,k(T))/' input
reject nonstrict 's/\$greater(/$greatereq(/' input
reject original_type 's/T:\$int/T:$rat/' input
reject wrong_input 's/2,b/1,b/' input
reject changed_label 's/,goal))/,bad))/'
reject changed_scope '/^tff(sk,/s/T:\$int/T:$real/'
reject changed_quantifier '/^tff(sk,/s/! \[/? [/'
reject wrong_direction '/^tff(sk,/s/\$less(T,k(T))/$less(k(T),T)/'
reject false_instance '/^tff(inst,/s/\$less(b,k(b))/$less(b,k(3))/'
reject repeated '/^tff(inst,/s/\$less(b,k(b))/$less($sum(b,1),k($sum(b,1)))/'
reject free '/^tff(inst,/s/\$less(b,k(b))/$less(T,k(T))/'
reject wrong_sort '/^tff(inst,/s/\$less(b,k(b))/$less(2.0,k(2.0))/'
reject altered_term '/^tff(inst,/s/k(\$sum(b,1))/k($sum(b,2))/'
reject altered_guard '/^tff(inst,/s/\$less(2,b)/$less(1,b)/'
reject dropped_guard '/^tff(inst,/s/\$less(2,b) & //'
reject changed_sign '/^tff(inst,/s/~ \$less(3,/$less(3,/'
reject unexpected_bind '/^tff(inst,/s/status(thm)/status(thm),bind(T,b)/'
reject hidden_info '/^tff(inst,/s/))\.$/),[status(cth)])./'
reject quoted_rule "s/inference(instantiation,/inference('instantiation',/"
reject missing_justification '/^tff(inst,/s/\[sk\]/[negative]/'
reject false_cut 's/h2:1/h2:2/'
reject false_constant 's/,-2)/,-1)/'
reject altered_unit '/^tff(unit3,/s/\$sum(b,1)/$sum(b,2)/'
reject wrong_close 's/\[second,unit3\]/[second,unit2]/'
reject bad_rule 's/inference(instantiation/inference(unsupported/'

if [[ $# -ge 2 ]]; then
  for id in ARI601_1 ARI617_1 ARI696_1; do
    cp "$2/$id/input" "$stage/original"
    cp "$2/$id/proof.p" "$stage/base"
    case $id in
      ARI601_1)
        sample "$id" tv10
        reject orientation 's/\$greater(f(X),X)/$greater(X,f(X))/' input
        reject ground_list '/^tff(tv3,/s/3, f(3)/3, f(4)/'
        reject original_tail '/^tff(tv3,/s/\$less(3, a)/$less(2, a)/'
        reject cut_value '/^tff(tv4,/s/h3:1/h3:2/'
        ;;
      ARI617_1)
        sample "$id" tv95
        reject altered_original 's/\$lesseq(0,g(X))/$lesseq(1,g(X))/' input
        reject skolem_type '/^tff(sk_X_type,/s/\$int/$rat/'
        reject binding 's/bind(X, sk_X)/bind(Y, sk_X)/'
        reject symbol 's/new_symbols(skolem, \[sk_X\])/new_symbols(skolem, [foreign])/'
        reject wrong_witness '/^tff(tv2,/s/g(sk_X)/g(0)/'
        reject stale_instance '/^tff(tv3,/s/f(0), 0/f(sk_X), 0/'
        reject inconsistent '/^tff(tv3,/s/g(0) = 0/g(0) = sk_X/'
        reject missing_tail '/^tff(tv3,/s/ & f(sk_X) != g(sk_X)//'
        reject wrong_conjunct '/^tff(tv4,/s/g(f(sk_X))/g(g(sk_X))/'
        reject altered_round '/rounding(r1/s/], 2)/], 3)/'
        reject false_coefficient '/^tff(tv5,/s/h3:-1/h3:1/'
        reject false_factor '/^tff(tv9,/s/\$less(g(sk_X), 0) | //'
        reject false_terminal '/^tff(tv95,/s/tv62/tv60/'
        ;;
      ARI696_1)
        sample "$id" tv13
        reject original_product 's/\$product(d,b)/$product(d,a)/' input
        reject original_axiom 's/\$difference(a,2)/$difference(a,3)/' input
        reject alias_label '/^tff(tv0,/s/, conj)/, eq)/'
        reject role_change '/^tff(tv0,/s/conjecture/axiom/'
        reject altered_coefficient '/^tff(tv0,/s/\$product(-2,/$product(-3,/'
        reject changed_zero '/^tff(tv0,/s/ = 0,/ = 1,/'
        reject extra_justification '/^tff(tv0,/s/))\.$/),[status(cth)])./'
        reject changed_axiom '/^tff(tv10,/s/\$product(2,/$product(3,/'
        reject changed_sign '/^tff(tv10,/s/ = 0,/ != 0,/'
        reject wrong_sum '/^tff(tv3,/s/h2:-1/h2:1/'
        reject trichotomy '/^tff(tv4,/s/\$less(0,/$less(1,/'
        reject wrong_factor '/^tff(tv6,/s/ != 0/ = 0/'
        reject wrong_final '/^tff(tv13,/s/tv12/tv11/'
        ;;
    esac
  done
fi
echo 'Grouped integer instantiation, polynomial normalization and refusal controls passed'
