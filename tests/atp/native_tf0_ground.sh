#!/usr/bin/env bash
# The strict replay of a typed refutation by instances: a hand-written proof,
# then copies of it with one step made wrong, each of which must be refused.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1
bad=0

# verdict NAME WANT: replay $stage/NAME/proof beside its problem
verdict() {
  local got
  got=$(cd "$stage/$1" && timeout 20 "$checker" --check --szs proof 2>&1 |
        sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)
  if [ "$got" != "$2" ]; then
    echo "$1: ${got:-no answer}, expected $2" >&2
    bad=1
  fi
}

mkdir "$stage/colors"
cat > "$stage/colors/input" <<'P'
tff(color_type, type, color: $tType).
tff(shape_type, type, shape: $tType).
tff(red_type, type, red: color).
tff(blue_type, type, blue: color).
tff(box_type, type, box: shape).
tff(p_type, type, p: (color * shape) > $o).
tff(q_type, type, q: color > $o).
tff(r_type, type, r: (color * shape) > $o).
tff(two, axiom, ! [X: color] : (X = red | X = blue)).
tff(all, axiom, ! [S: shape, X: color] : (q(X) <=> p(X,S))).
tff(some, axiom, ? [X: color] : (q(X) & ! [S: shape] : ? [Y: color] : ~ r(Y,S))).
tff(none, negated_conjecture, ! [X: color] : ~ p(X,box)).
P
cat > "$stage/colors/proof" <<'P'
% SZS output start Proof for input
tff(w0_type, type, sK0: color).
tff(w1_type, type, sK1: shape > color).
tff(f0, axiom, ! [X: color] : (red = X | X = blue), file('input', two)).
tff(f0_nnf, plain, ! [X: color] : (X = red | X = blue), inference(nnf_transformation, [status(thm)], [f0])).
tff(c0, plain, ! [X0: color] : (X0 = red | X0 = blue), inference(cnf_transformation, [status(thm)], [f0_nnf])).
tff(f1, axiom, ! [S: shape, X: color] : (q(X) <=> p(X,S)), file('input', all)).
tff(f1_nnf, plain, ! [S: shape, X: color] : ((~ q(X) | p(X,S)) & (q(X) | ~ p(X,S))), inference(nnf_transformation, [status(thm)], [f1])).
tff(f1_pd, plain, ! [S: shape, X: color] : (q(X) => p(X,S)), inference(unused_predicate_definition_removal, [status(thm)], [f1])).
tff(c1, plain, ! [X1: shape, X0: color] : (p(X0,X1) | ~ q(X0)), inference(cnf_transformation, [status(thm)], [f1_nnf])).
tff(f2, axiom, ? [X: color] : (q(X) & ! [S: shape] : ? [Y: color] : ~ r(Y,S)), file('input', some)).
tff(f2_nnf, plain, ? [X: color] : (q(X) & ! [S: shape] : ? [Y: color] : ~ r(Y,S)), inference(nnf_transformation, [status(thm)], [f2])).
tff(f2_sk, plain, ! [S: shape] : (q(sK0) & ~ r(sK1(S),S)), inference(skolemisation, [status(esa), new_symbols(skolem, [sK0, sK1])], [f2_nnf])).
tff(c2, plain, q(sK0), inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(f3, negated_conjecture, ! [X: color] : ~ p(X,box), file('input', none)).
tff(c3, plain, ! [X0: color] : ~ p(X0,box), inference(cnf_transformation, [status(thm)], [f3])).
tff(e0, plain, ! [X0: color, X1: color] : (X0 != X1 | ~ q(X0) | q(X1)), inference(equality_axiom, [status(thm)], [theory(equality)])).
tff(g0, plain, (sK0 = red | sK0 = blue), inference(instantiate, [status(thm)], [c0])).
tff(g1, plain, (~ q(red) | p(red,box)), inference(instantiate, [status(thm)], [c1])).
tff(g2, plain, (~ q(blue) | p(blue,box)), inference(instantiate, [status(thm)], [c1])).
tff(g3, plain, (sK0 != red | ~ q(sK0) | q(red)), inference(instantiate, [status(thm)], [e0])).
tff(g4, plain, (sK0 != blue | ~ q(sK0) | q(blue)), inference(instantiate, [status(thm)], [e0])).
tff(g5, plain, ~ p(red,box), inference(instantiate, [status(thm)], [c3])).
tff(g6, plain, ~ p(blue,box), inference(instantiate, [status(thm)], [c3])).
tff(k0, plain, ((sK0 = red | sK0 = blue) & (~ q(red) | p(red,box)) & (~ q(blue) | p(blue,box)) & q(sK0)), inference(conjunction, [status(thm)], [g0, g1, g2, c2])).
tff(end, plain, $false, inference(sat_refutation, [status(thm)], [k0, g3, g4, g5, g6])).
% SZS output end Proof for input
P
verdict colors VerifiedGood

# wrong NAME PATTERN REPLACEMENT: the proof with one line changed
wrong() {
  mkdir "$stage/$1"
  cp "$stage/colors/input" "$stage/$1/input"
  sed "s/$2/$3/" "$stage/colors/proof" > "$stage/$1/proof"
  if cmp -s "$stage/colors/proof" "$stage/$1/proof"; then
    echo "$1: the edit changed nothing" >&2
    bad=1
  fi
  verdict "$1" Unknown
}

wrong leaf_text          '^tff(f0, axiom, ! \[X: color\] : (red = X | X = blue)' 'tff(f0, axiom, ! [X: color] : (red = X | X = red)'
wrong leaf_role          '^tff(f3, negated_conjecture' 'tff(f3, axiom'
wrong leaf_name          "file('input', none)" "file('input', two)"
wrong leaf_file          "file('input', none)" "file('other', none)"
wrong nnf_sign           '((~ q(X) | p(X,S)) & (q(X) | ~ p(X,S)))' '((q(X) | p(X,S)) \& (q(X) | ~ p(X,S)))'
wrong half_sign          '(q(X) => p(X,S))' '(q(X) => ~ p(X,S))'
wrong half_parent        '(q(X) => p(X,S)), inference(unused_predicate_definition_removal, \[status(thm)\], \[f1\]' '(q(X) => p(X,S)), inference(unused_predicate_definition_removal, [status(thm)], [f0]'
wrong nnf_quantifier     '^tff(f2_nnf, plain, ? \[X: color\]' 'tff(f2_nnf, plain, ! [X: color]'
wrong witness_argument   'r(sK1(S),S)' 'r(sK0,S)'
wrong witness_repeated   '(q(sK0) & ~ r(sK1(S),S))' '(q(sK1(S)) \& ~ r(sK1(S),S))'
wrong witness_old        '(q(sK0) & ~ r' '(q(red) \& ~ r'
wrong clause_sign        '^tff(c1, plain, \(.*\) (p(X0,X1) | ~ q(X0))' 'tff(c1, plain, \1 (p(X0,X1) | q(X0))'
wrong clause_drops       '^tff(c0, plain, ! \[X0: color\] : (X0 = red | X0 = blue)' 'tff(c0, plain, ! [X0: color] : (X0 = red)'
wrong instance_sort      '^tff(g1, plain, (~ q(red) | p(red,box))' 'tff(g1, plain, (~ q(box) | p(box,box))'
wrong instance_terms     '^tff(g1, plain, (~ q(red) | p(red,box))' 'tff(g1, plain, (~ q(blue) | p(red,box))'
wrong instance_drops     '^tff(g1, plain, (~ q(red) | p(red,box))' 'tff(g1, plain, (p(red,box))'
wrong equality_missing   '(X0 != X1 | ~ q(X0) | q(X1))' '(~ q(X0) | q(X1))'
wrong equality_predicate '(X0 != X1 | ~ q(X0) | q(X1))' '(X0 != X1 | q(X0) | q(X1))'
wrong conjunction_extra  ' & q(sK0)), inference(conjunction' ' \& q(sK0) \& q(red)), inference(conjunction'
wrong conjunction_other  ' & q(sK0)), inference(conjunction' ' \& q(red)), inference(conjunction'
wrong refutation_short   '\[k0, g3, g4, g5, g6\]' '[k0, g3, g4, g5]'
wrong refutation_open    '\[k0, g3, g4, g5, g6\]' '[k0, g3, g4, g5, c3]'
wrong refutation_later   '\[g0, g1, g2, c2\]' '[g0, g1, g2, end]'
wrong status             'inference(instantiate, \[status(thm)\], \[c0\])' 'inference(instantiate, [status(esa)], [c0])'
wrong symbol_new         '^tff(g5, plain, ~ p(red,box)' 'tff(g5, plain, ~ p(green,box)'
wrong symbol_retyped     '^tff(w0_type, type, sK0: color)' 'tff(w0_type, type, sK0: shape)'
wrong symbol_original    '^tff(w0_type, type, sK0: color)' 'tff(w0_type, type, red: shape)'

# A witness inside the scope of a universal variable may not be a constant:
# the problem below has a model with two elements.
mkdir "$stage/scope"
cat > "$stage/scope/input" <<'P'
tff(color_type, type, color: $tType).
tff(d_type, type, d: (color * color) > $o).
tff(other, axiom, ! [X: color] : ? [Y: color] : d(X,Y)).
tff(irreflexive, axiom, ! [X: color] : ~ d(X,X)).
P
cat > "$stage/scope/proof" <<'P'
% SZS output start Proof for input
tff(w0_type, type, sK0: color).
tff(f0, axiom, ! [X: color] : ? [Y: color] : d(X,Y), file('input', other)).
tff(f0_sk, plain, ! [X: color] : d(X,sK0), inference(skolemisation, [status(esa), new_symbols(skolem, [sK0])], [f0])).
tff(f1, axiom, ! [X: color] : ~ d(X,X), file('input', irreflexive)).
tff(g0, plain, d(sK0,sK0), inference(instantiate, [status(thm)], [f0_sk])).
tff(g1, plain, ~ d(sK0,sK0), inference(instantiate, [status(thm)], [f1])).
tff(end, plain, $false, inference(sat_refutation, [status(thm)], [g0, g1])).
% SZS output end Proof for input
P
verdict scope Unknown

# A normal form has no $true and no $false.
mkdir "$stage/constants"
cat > "$stage/constants/input" <<'P'
tff(color_type, type, color: $tType).
tff(red_type, type, red: color).
tff(p_type, type, p: color > $o).
tff(q_type, type, q: color > $o).
tff(both, axiom, (! [X: color] : (p(X) => (q(X) => $true)) => ~ (~ ((p(red) <=> $true)) | ~ (((q(red) & p(red)) => $true))))).
tff(neither, axiom, ! [X: color] : (((p(X) <~> $true) | $false) & ($false => q(X)) & ((q(X) | $true) <= p(X)))).
P
cat > "$stage/constants/proof" <<'P'
% SZS output start Proof for input
tff(f0, axiom, (! [X: color] : (p(X) => (q(X) => $true)) => ~ (~ ((p(red) <=> $true)) | ~ (((q(red) & p(red)) => $true)))), file('input', both)).
tff(f0_nnf, plain, p(red), inference(ennf_transformation, [status(thm)], [f0])).
tff(f1, axiom, ! [X: color] : (((p(X) <~> $true) | $false) & ($false => q(X)) & ((q(X) | $true) <= p(X))), file('input', neither)).
tff(f1_nnf, plain, ! [X: color] : ~ p(X), inference(nnf_transformation, [status(thm)], [f1])).
tff(g1, plain, ~ p(red), inference(instantiate, [status(thm)], [f1_nnf])).
tff(end, plain, $false, inference(sat_refutation, [status(thm)], [f0_nnf, g1])).
% SZS output end Proof for input
P
verdict constants VerifiedGood

# A clause may cite the formula itself.
mkdir "$stage/clauses"
cp "$stage/constants/input" "$stage/clauses/input"
sed 's/inference(nnf_transformation/inference(cnf_transformation/' "$stage/constants/proof" > "$stage/clauses/proof"
verdict clauses VerifiedGood

# The same shapes over satisfiable axioms: every fold below is wrong.
folded() {
  local shape
  for shape in constants clauses; do
    mkdir "$stage/$1.$shape"
    sed "s/^tff(neither, .*/tff(neither, axiom, $2)./" "$stage/$shape/input" > "$stage/$1.$shape/input"
    sed "s/^tff(f1, .*/tff(f1, axiom, $2, file('input', neither))./" "$stage/$shape/proof" > "$stage/$1.$shape/proof"
    verdict "$1.$shape" Unknown
  done
}
folded fold_or       '! [X: color] : (~ p(X) | $true)'
folded fold_implies  '! [X: color] : (p(X) => $true)'
folded fold_follows  '! [X: color] : ($true <= p(X))'
folded fold_premise  '! [X: color] : ($false => ~ p(X))'
folded fold_iff      '! [X: color] : (p(X) <=> $true)'
folded fold_xor      '! [X: color] : (p(X) <~> $false)'
folded fold_nor      '! [X: color] : (~ p(X) ~| $false)'
folded fold_nand     '! [X: color] : (p(X) ~\& $false)'
folded fold_exists   '? [X: color] : (~ p(X) | $false)'
folded fold_dropped  '! [X: color] : (~ p(X) | (q(X) \& $true))'

# A clause under an existential quantifier follows when it does not depend on
# the witness.
inside() {
  mkdir "$stage/$1"
  cat > "$stage/$1/input" <<P
tff(color_type, type, color: \$tType).
tff(red_type, type, red: color).
tff(p_type, type, p: color > \$o).
tff(q_type, type, q: color > \$o).
tff(r_type, type, r: (color * color) > \$o).
tff(some, axiom, $3).
tff(none, axiom, ~ $5).
P
  cat > "$stage/$1/proof" <<P
% SZS output start Proof for input
tff(f0, axiom, $3, file('input', some)).
tff(c0, plain, $4, inference(cnf_transformation, [status(thm)], [f0])).
tff(g0, plain, $5, inference(instantiate, [status(thm)], [c0])).
tff(f1, axiom, ~ $5, file('input', none)).
tff(end, plain, \$false, inference(sat_refutation, [status(thm)], [g0, f1])).
% SZS output end Proof for input
P
  verdict "$1" "$2"
}
inside exists_apart    VerifiedGood '? [X: color] : (p(X) & ! [Y: color] : q(Y))' '! [Y: color] : q(Y)' 'q(red)'
inside exists_nested   VerifiedGood '! [Y: color] : ? [X: color] : (r(X,Y) & (q(Y) | q(red)))' '! [Y: color] : (q(Y) | q(red))' '(q(red) | q(red))'
inside exists_negated  VerifiedGood '~ (! [X: color] : (p(X) => ~ q(red)))' 'q(red)' 'q(red)'
inside exists_constant Unknown '? [X: color] : p(X)' 'p(red)' 'p(red)'
inside exists_variable Unknown '? [X: color] : p(X)' '! [X: color] : p(X)' 'p(red)'
inside exists_outer    Unknown '? [X: color] : ! [Y: color] : r(X,Y)' '! [Y: color] : r(red,Y)' 'r(red,red)'
inside exists_inner    Unknown '! [Y: color] : ? [X: color] : r(X,Y)' '! [X: color] : r(X,X)' 'r(red,red)'
inside exists_shadow   Unknown '? [X: color] : (! [X: color] : (q(X) | ~ q(X)) & p(X))' '! [X: color] : p(X)' 'p(red)'
inside exists_retry    Unknown '(? [X: color] : (r(X,red) & r(red,X)) | ? [X: color] : r(red,X))' 'r(red,red)' 'r(red,red)'

# One element of a sort says nothing about another sort.
mkdir "$stage/sorts"
cat > "$stage/sorts/input" <<'P'
tff(color_type, type, color: $tType).
tff(shape_type, type, shape: $tType).
tff(red_type, type, red: color).
tff(box_type, type, box: shape).
tff(ball_type, type, ball: shape).
tff(one, axiom, ! [X: color] : X = red).
tff(two, axiom, box != ball).
P
cat > "$stage/sorts/proof" <<'P'
% SZS output start Proof for input
tff(f0, axiom, ! [X: color] : X = red, file('input', one)).
tff(f1, axiom, box != ball, file('input', two)).
tff(g0, plain, box = red, inference(instantiate, [status(thm)], [f0])).
tff(g1, plain, ball = red, inference(instantiate, [status(thm)], [f0])).
tff(e0, plain, (box != red | ball != red | box = ball), inference(equality_axiom, [status(thm)], [theory(equality)])).
tff(end, plain, $false, inference(sat_refutation, [status(thm)], [g0, g1, e0, f1])).
% SZS output end Proof for input
P
verdict sorts Unknown

exit $bad
