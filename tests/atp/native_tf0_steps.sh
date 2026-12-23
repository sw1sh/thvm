#!/usr/bin/env bash
# The strict replay of typed proof steps with arithmetic, equality, names and
# witnesses: small correct proofs, and copies of them with one line made
# wrong, each of which must be refused.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1
bad=0
base=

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

# problem NAME: the problem on standard input
problem() {
  base=$1
  mkdir "$stage/$1"
  cat > "$stage/$1/input"
}

# right: the proof on standard input holds
right() {
  { echo "% SZS output start Proof for input"; cat; echo "% SZS output end Proof for input"; } > "$stage/$base/proof"
  verdict "$base" VerifiedGood
}

# wrong NAME PATTERN REPLACEMENT: the proof with one line changed
wrong() {
  local name=$base-$1
  mkdir "$stage/$name"
  cp "$stage/$base/input" "$stage/$name/input"
  sed "s/$2/$3/" "$stage/$base/proof" > "$stage/$name/proof"
  if cmp -s "$stage/$base/proof" "$stage/$name/proof"; then
    echo "$name: the edit changed nothing" >&2
    bad=1
  fi
  verdict "$name" Unknown
}

# --- a rewrite rule under a split, used twice, and a parent that is true ------

problem rewrites <<'P'
tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(f_type, type, f: $int > $int).
tff(p_type, type, p: ($int * $int) > $o).
tff(q_type, type, q: $o).
tff(zero, axiom, ! [X: $int] : (f(X) = 0 | q)).
tff(both, axiom, p(f(a),f(b))).
tff(no_q, axiom, ~ q).
tff(goal, conjecture, p(0,0)).
P
right <<'P'
tff(f0, axiom, ! [X: $int] : (f(X) = 0 | q), file('input', zero)).
tff(f1, axiom, p(f(a),f(b)), file('input', both)).
tff(t0, plain, $true, inference(evaluation, [status(thm)], [f1])).
tff(s0, plain, (p(0,0) | q), inference(demodulation, [status(thm)], [f1, f0])).
tff(s1, plain, (p(0,0) | q), inference(demodulation, [status(thm)], [s0, t0])).
tff(f2, axiom, ~ q, file('input', no_q)).
tff(f3, conjecture, p(0,0), file('input', goal)).
tff(n3, negated_conjecture, ~ p(0,0), inference(negated_conjecture, [status(cth)], [f3])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s1, f2, n3])).
P
wrong lost_guard '^tff(s0, plain, (p(0,0) | q)' 'tff(s0, plain, p(0,0)'
wrong value      '^tff(s0, plain, (p(0,0) | q)' 'tff(s0, plain, (p(0,1) | q)'
wrong true_only  '\[s0, t0\]' '[t0, t0]'

# --- bounds on integers -------------------------------------------------------

problem bounds <<'P'
tff(a_type, type, a: $int).
tff(p_type, type, p: $int > $o).
tff(low, axiom, $less(2,a)).
tff(high, hypothesis, $lesseq(a,3)).
tff(three, axiom, p(3)).
tff(goal, conjecture, p(a)).
P
right <<'P'
tff(f0, axiom, $less(2,a), file('input', low)).
tff(f1, axiom, ~ $less(3,a), file('input', high)).
tff(s0, plain, a = 3, inference(arithmetic, [status(thm)], [f0, f1])).
tff(f2, axiom, p(3), file('input', three)).
tff(s1, plain, p(a), inference(demodulation, [status(thm)], [f2, s0])).
tff(f3, conjecture, p(a), file('input', goal)).
tff(n3, negated_conjecture, ~ p(a), inference(negated_conjecture, [status(cth)], [f3])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s1, n3])).
P
wrong value      '^tff(s0, plain, a = 3' 'tff(s0, plain, a = 4'
wrong one_bound  'inference(arithmetic, \[status(thm)\], \[f0, f1\])' 'inference(arithmetic, [status(thm)], [f0])'
wrong strict     '^tff(f1, axiom, ~ $less(3,a)' 'tff(f1, axiom, $less(a,3)'
wrong other      '^tff(s1, plain, p(a)' 'tff(s1, plain, p(2)'
wrong no_unit    '\[f2, s0\]' '[f2, f0]'
wrong goal_axiom '^tff(f3, conjecture, p(a)' 'tff(f3, axiom, p(a)'
wrong goal_sign  '^tff(n3, negated_conjecture, ~ p(a)' 'tff(n3, negated_conjecture, p(a)'
wrong unnegated  '^tff(n3, negated_conjecture, ~ p(a), inference(negated_conjecture, \[status(cth)\], \[f3\]' 'tff(n3, plain, ~ p(a), inference(resolution, [status(thm)], [f3]'
wrong goal_used  '\[s1, n3\]' '[s1, f3]'
wrong false      '\[s1, n3\]' '[f2, n3]'
wrong later      '\[f0, f1\]' '[f0, end]'

# The same bounds leave more than one real number.
problem reals <<'P'
tff(a_type, type, a: $real).
tff(p_type, type, p: $real > $o).
tff(low, axiom, $less(2.0,a)).
tff(high, axiom, $lesseq(a,3.0)).
tff(three, axiom, p(3.0)).
tff(goal, conjecture, p(a)).
P
cat > "$stage/reals/proof" <<'P'
% SZS output start Proof for input
tff(f0, axiom, $less(2.0,a), file('input', low)).
tff(f1, axiom, ~ $less(3.0,a), file('input', high)).
tff(s0, plain, a = 3.0, inference(arithmetic, [status(thm)], [f0, f1])).
tff(f2, axiom, p(3.0), file('input', three)).
tff(s1, plain, p(a), inference(demodulation, [status(thm)], [f2, s0])).
tff(f3, conjecture, p(a), file('input', goal)).
tff(n3, negated_conjecture, ~ p(a), inference(negated_conjecture, [status(cth)], [f3])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s1, n3])).
% SZS output end Proof for input
P
verdict reals Unknown

# --- a decimal of more places than a power of ten has room for ----------------

problem decimals <<'P'
tff(p_type, type, p: $real > $o).
tff(half, axiom, ! [X: $real] : (p(X) => p($product(0.5,X)))).
tff(start, axiom, p(0.000000000000001332267629550187848508358001708984375)).
tff(goal, conjecture, p(0.0000000000000006661338147750939242541790008544921875)).
P
right <<'P'
tff(f0, axiom, ! [X: $real] : (p(X) => p($product(0.5,X))), file('input', half)).
tff(c0, plain, ! [X0: $real] : (~ p(X0) | p($product(0.5,X0))), inference(cnf_transformation, [status(thm)], [f0])).
tff(f1, axiom, p(0.000000000000001332267629550187848508358001708984375), file('input', start)).
tff(s0, plain, p($product(0.5,0.000000000000001332267629550187848508358001708984375)), inference(resolution, [status(thm)], [c0, f1])).
tff(s1, plain, p(0.0000000000000006661338147750939242541790008544921875), inference(evaluation, [status(thm)], [s0])).
tff(f2, conjecture, p(0.0000000000000006661338147750939242541790008544921875), file('input', goal)).
tff(f2_neg, negated_conjecture, ~ p(0.0000000000000006661338147750939242541790008544921875), inference(negated_conjecture, [status(cth)], [f2])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s1, f2_neg])).
P
wrong value '921875), inference(evaluation' '921876), inference(evaluation'

# --- the problem's formulas ---------------------------------------------------

# Two formulas have one name, and a binder has a variable it does not use.
problem leaves <<'P'
tff(f_type, type, f: $int > $int).
tff(p_type, type, p: $int > $o).
tff(ax, axiom, ! [X: $int, Y: $int] : $lesseq(f(X),3)).
tff(ax, axiom, ! [X: $int] : ($greater(f(X),2) => p(X))).
tff(no, axiom, ? [Y: $int] : $greatereq($difference(f(1),1),2)).
tff(goal, conjecture, ? [X: $int] : p(X)).
P
right <<'P'
tff(f0, axiom, ! [X: $int] : ~ $less(3,f(X)), file('input', ax)).
tff(f1, axiom, ! [X: $int] : (~ $less(2,f(X)) | p(X)), file('input', ax)).
tff(f2, axiom, ~ $less(f(1),3), file('input', no)).
tff(f3, conjecture, ? [X: $int] : p(X), file('input', goal)).
tff(n3, negated_conjecture, ~ ? [X: $int] : p(X), inference(negated_conjecture, [status(cth)], [f3])).
tff(c3, plain, ! [X: $int] : ~ p(X), inference(cnf_transformation, [status(thm)], [n3])).
tff(i1, plain, (~ $less(2,f(1)) | p(1)), inference(instantiate, [status(thm)], [f1])).
tff(end, plain, $false, inference(resolution, [status(thm)], [i1, f2, c3])).
P
wrong bound      '^tff(f2, axiom, ~ $less(f(1),3)' 'tff(f2, axiom, ~ $less(f(1),4)'
wrong strict     '^tff(f0, axiom, ! \[X: $int\] : ~ $less(3,f(X))' 'tff(f0, axiom, ! [X: $int] : $less(f(X),3)'
wrong quantifier '^tff(f0, axiom, ! \[X: $int\]' 'tff(f0, axiom, ? [X: $int]'
wrong name       "(~ \$less(2,f(X)) | p(X)), file('input', ax)" "(~ \$less(2,f(X)) | p(X)), file('input', no)"
wrong half       '(~ $less(2,f(X)) | p(X))' '(p(X))'
wrong goal       '^tff(f3, conjecture, ? \[X: $int\]' 'tff(f3, conjecture, ! [X: $int]'
wrong negation   '^tff(c3, plain, ! \[X: $int\]' 'tff(c3, plain, ? [X: $int]'

# --- a normal form does not depend on how many variables came before ----------

long() {
  local k
  for k in {1..60}; do
    printf '%s ! [I: $int] : f(N,I,%d) = %s' "$([ "$k" = 1 ] || echo ' &')" "$k" "$1"
  done
}
problem sums <<P
tff(f_type, type, f: (\$int * \$int * \$int) > \$int).
tff(all, axiom, ! [N: \$int] : ($(long '$difference(N,$sum(I,1))'))).
tff(goal, conjecture, f(5,1,1) = 3).
P
right <<P
tff(f0, axiom, ! [N: \$int] : ($(long '$sum(N,$sum($uminus(I),-1))')), file('input', all)).
tff(c0, plain, ! [X0: \$int, X1: \$int] : f(X0,X1,1) = \$sum(X0,\$sum(\$uminus(X1),-1)), inference(cnf_transformation, [status(thm)], [f0])).
tff(s0, plain, f(5,1,1) = \$sum(5,\$sum(\$uminus(1),-1)), inference(instantiate, [status(thm)], [c0])).
tff(s1, plain, f(5,1,1) = 3, inference(evaluation, [status(thm)], [s0])).
tff(f1, conjecture, f(5,1,1) = 3, file('input', goal)).
tff(f1_neg, negated_conjecture, f(5,1,1) != 3, inference(negated_conjecture, [status(cth)], [f1])).
tff(end, plain, \$false, inference(resolution, [status(thm)], [s1, f1_neg])).
P
wrong shift 'f(N,I,60) = $sum(N,$sum($uminus(I),-1))' 'f(N,I,60) = $sum(N,$sum($uminus(I),1))'

# --- instances of clauses with arithmetic -------------------------------------

problem growth <<'P'
tff(f_type, type, f: $int > $int).
tff(b_type, type, b: $int).
tff(grows, axiom, ! [X: $int, Y: $int] : ($less(X,Y) => $less(f(X),f(Y)))).
tff(goal, conjecture, $less(f(b),f($sum(b,2)))).
P
right <<'P'
tff(f0, axiom, ! [X: $int, Y: $int] : ($less(X,Y) => $less(f(X),f(Y))), file('input', grows)).
tff(c0, plain, ! [X0: $int, X1: $int] : (~ $less(X0,X1) | $less(f(X0),f(X1))), inference(cnf_transformation, [status(thm)], [f0])).
tff(f1, conjecture, $less(f(b),f($sum(b,2))), file('input', goal)).
tff(n1, negated_conjecture, ~ $less(f(b),f($sum(b,2))), inference(negated_conjecture, [status(cth)], [f1])).
tff(s0, plain, ~ $less(b,$sum(b,2)), inference(resolution, [status(thm)], [c0, n1])).
tff(end, plain, $false, inference(evaluation, [status(thm)], [s0])).
P
wrong direction '^tff(c0, plain, \(.*\) (~ $less(X0,X1)' 'tff(c0, plain, \1 (~ $less(X1,X0)'
wrong clause    '(~ $less(X0,X1) | $less(f(X0),f(X1)))' '($less(f(X0),f(X1)))'
wrong resolvent '^tff(s0, plain, ~ $less(b,$sum(b,2))' 'tff(s0, plain, ~ $less(b,$sum(b,-2))'
wrong evaluated '^tff(s0, plain, ~ $less(b,$sum(b,2))' 'tff(s0, plain, ~ $less($sum(b,2),b)'

# --- names for parts of a clause ----------------------------------------------

problem names <<'P'
tff(s_type, type, s: $tType).
tff(p_type, type, p: s > $o).
tff(q_type, type, q: s > $o).
tff(c_type, type, c: s).
tff(either, axiom, ! [X: s, Y: s] : (p(X) | q(Y))).
tff(not_p, axiom, ~ p(c)).
tff(not_q, axiom, ~ q(c)).
P
right <<'P'
tff(t0, type, spl0: $o).
tff(t1, type, spl1: $o).
tff(f0, axiom, ! [X: s, Y: s] : (p(X) | q(Y)), file('input', either)).
tff(d0, definition, (spl0 <=> ! [X: s] : p(X)), introduced(definition, [new_symbols(naming, [spl0])])).
tff(d1, definition, (spl1 <=> ! [X: s] : q(X)), introduced(definition, [new_symbols(naming, [spl1])])).
tff(s0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [f0, d0, d1])).
tff(p0, plain, ! [X: s] : (p(X) | ~ spl0), inference(avatar_component_clause, [status(thm)], [d0])).
tff(p1, plain, ! [X: s] : (q(X) | ~ spl1), inference(avatar_component_clause, [status(thm)], [d1])).
tff(f1, axiom, ~ p(c), file('input', not_p)).
tff(f2, axiom, ~ q(c), file('input', not_q)).
tff(r0, plain, ~ spl0, inference(resolution, [status(thm)], [p0, f1])).
tff(r1, plain, ~ spl1, inference(resolution, [status(thm)], [p1, f2])).
tff(end, plain, $false, inference(avatar_sat_refutation, [status(thm)], [s0, r0, r1])).
P
wrong shared    '! \[X: s, Y: s\] : (p(X) | q(Y)), file' '! [X: s] : (p(X) | q(X)), file'
wrong component '(p(X) | ~ spl0)' '(p(X) | spl0)'
wrong other     '(p(X) | ~ spl0)' '(p(X) | ~ spl1)'
wrong weaker    '^tff(s0, plain, (spl0 | spl1)' 'tff(s0, plain, (spl0)'
wrong uncited   '\[f0, d0, d1\]' '[f0, d0]'
wrong cyclic    '(spl0 <=> ! \[X: s\] : p(X))' '(spl0 <=> ~ spl0)'
wrong mutual    '(spl0 <=> ! \[X: s\] : p(X))' '(spl0 <=> ~ spl1)'
wrong pair      '(spl0 <=> ! \[X: s\] : p(X))' '(spl0 <=> ~ spl1)/;s/(spl1 <=> ! \[X: s\] : q(X))/(spl1 <=> spl0)'
wrong open      '(spl0 <=> ! \[X: s\] : p(X))' '(spl0 <=> p(X))'
wrong unnamed   '\[new_symbols(naming, \[spl0\])\]' '[new_symbols(naming, [spl1])]'
wrong old_name  '^tff(t0, type, spl0: $o)' 'tff(t0, type, p: $o)'

problem true_name <<'P'
tff(p_type, type, p: $o).
tff(q_type, type, q: $o).
tff(either, axiom, p | q).
tff(not_q, axiom, ~ q).
tff(goal, conjecture, p).
P
right <<'P'
tff(t0, type, spl0: $o).
tff(d0, definition, (spl0 <=> ! [X: $int] : $true), introduced(definition, [new_symbols(naming, [spl0])])).
tff(f0, axiom, p | q, file('input', either)).
tff(s0, plain, spl0, inference(avatar_split_clause, [status(thm)], [d0])).
tff(s1, plain, (spl0 | p), inference(avatar_split_clause, [status(thm)], [d0])).
tff(p0, plain, (p | q | ~ spl0), inference(avatar_component_clause, [status(thm)], [f0, d0])).
tff(f1, axiom, ~ q, file('input', not_q)).
tff(g0, conjecture, p, file('input', goal)).
tff(g1, negated_conjecture, ~ p, inference(negated_conjecture, [status(cth)], [g0])).
tff(end, plain, $false, inference(resolution, [status(thm)], [p0, s0, f1, g1])).
P
wrong denied '^tff(s0, plain, spl0' 'tff(s0, plain, ~ spl0'
wrong false  '(spl0 <=> ! \[X: $int\] : $true)' '(spl0 <=> $false)'
wrong absent '^tff(s1, plain, (spl0 | p), \(.*\)\[d0\]' 'tff(s1, plain, (spl0 | p), \1[g0]'
wrong untyped   '^tff(t0, type, spl0: $o)' 'tff(t0, type, spl9: $o)'

# A name for p(X) may not leave out another variable of its definition, nor
# may a definition of the problem that has one be unfolded.
problem lost_variable <<'P'
tff(s_type, type, s: $tType).
tff(p_type, type, p: s > $o).
tff(r_type, type, r: (s * s) > $o).
tff(each, axiom, ! [X: s] : ? [Y: s] : ~ r(X,Y)).
tff(same, axiom, ! [X: s, Y: s] : (p(X) <=> r(X,Y))).
tff(some, axiom, ? [X: s] : p(X)).
P
cat > "$stage/lost_variable/proof" <<'P'
% SZS output start Proof for input
tff(t0, type, sK0: s).
tff(f0, axiom, ? [X: s] : p(X), file('input', some)).
tff(f1, axiom, ! [X: s, Y: s] : (p(X) <=> r(X,Y)), file('input', same)).
tff(k0, plain, ! [Y: s] : r(sK0,Y), inference(skolemize, [status(esa), new_symbols(skolem, [sK0])], [f0, f1])).
tff(f2, axiom, ! [X: s] : ? [Y: s] : ~ r(X,Y), file('input', each)).
tff(end, plain, $false, inference(resolution, [status(thm)], [k0, f2])).
% SZS output end Proof for input
P
verdict lost_variable Unknown
sed -i.old -e '/^tff(k0/d' -e '/^tff(end/d' -e '/^% SZS output end/d' "$stage/lost_variable/proof"
cat >> "$stage/lost_variable/proof" <<'P'
tff(t1, type, n: s > $o).
tff(d0, definition, ! [X: s, Y: s] : (n(X) <=> r(X,Y)), introduced(definition, [new_symbols(naming, [n])])).
tff(end, plain, $false, inference(resolution, [status(thm)], [d0, f0])).
% SZS output end Proof for input
P
verdict lost_variable Unknown

# --- witnesses through definitions and equivalences ---------------------------

problem witness <<'P'
tff(s_type, type, s: $tType).
tff(p_type, type, p: s > $o).
tff(r_type, type, r: (s * s) > $o).
tff(q_type, type, q: s > $o).
tff(same, axiom, ! [X: s] : (p(X) <=> ? [Y: s] : r(X,Y))).
tff(all, axiom, ! [X: s] : p(X)).
tff(none, axiom, ! [X: s, Y: s] : ~ r(X,Y)).
P
right <<'P'
tff(t0, type, sK0: s > s).
tff(f0, axiom, ! [X: s] : p(X), file('input', all)).
tff(f1, axiom, ! [X: s] : (p(X) <=> ? [Y: s] : r(X,Y)), file('input', same)).
tff(k0, plain, ! [X: s] : r(X,sK0(X)), inference(skolemize, [status(esa), new_symbols(skolem, [sK0])], [f0, f1])).
tff(f2, axiom, ! [X: s, Y: s] : ~ r(X,Y), file('input', none)).
tff(end, plain, $false, inference(resolution, [status(thm)], [k0, f2])).
P
wrong status    '^\(tff(k0, .*\)status(esa)' '\1status(thm)'
wrong constant  '\(.*\)r(X,sK0(X))\(.*\)' '\1r(X,X)\2'
wrong swapped   'r(X,sK0(X))' 'r(sK0(X),X)'
wrong uncited   '\[f0, f1\]' '[f0]'
wrong reversed  '^tff(k0, plain, ! \[X: s\] : r' 'tff(k0, plain, ! [X: s] : ~ r'
wrong universal '! \[X: s\] : (p(X) <=> ? \[Y: s\] : r(X,Y))' '! [X: s] : (p(X) <=> ! [Y: s] : r(X,Y))'
wrong rename    '^tff(t0, type, sK0: s > s)' 'tff(t0, type, sK0: s > $o)'

problem equivalence <<'P'
tff(s_type, type, s: $tType).
tff(p_type, type, p: s > $o).
tff(q_type, type, q: $o).
tff(same, axiom, (q <=> ! [X: s] : p(X))).
tff(yes, axiom, q).
tff(goal, conjecture, ! [X: s] : p(X)).
P
right <<'P'
tff(t0, type, sK0: s).
tff(t1, type, sK1: s).
tff(f0, axiom, (q <=> ! [X: s] : p(X)), file('input', same)).
tff(k0, plain, ! [X: s] : ((~ q | p(X)) & (q | ~ p(sK0))), inference(skolemize, [status(esa), new_symbols(skolem, [sK0])], [f0])).
tff(f1, axiom, q, file('input', yes)).
tff(f2, conjecture, ! [X: s] : p(X), file('input', goal)).
tff(n2, negated_conjecture, ~ ! [X: s] : p(X), inference(negated_conjecture, [status(cth)], [f2])).
tff(k2, plain, ~ p(sK1), inference(skolemize, [status(esa), new_symbols(skolem, [sK1])], [n2])).
tff(c0, plain, ! [X: s] : (~ q | p(X)), inference(cnf_transformation, [status(thm)], [k0])).
tff(end, plain, $false, inference(resolution, [status(thm)], [c0, f1, k2])).
P
wrong half    '((~ q | p(X)) & (q | ~ p(sK0)))' '((q | p(X)) \& (q | ~ p(sK0)))'
wrong witness '((~ q | p(X)) & (q | ~ p(sK0)))' '((~ q | p(X)) \& (~ q | ~ p(sK0)))'
wrong reused  '^tff(k2, plain, ~ p(sK1), inference(skolemize, \[status(esa), new_symbols(skolem, \[sK1\])\]' 'tff(k2, plain, ~ p(sK0), inference(skolemize, [status(esa), new_symbols(skolem, [sK0])]'

# --- normal forms in another order, one half of a definition ------------------

problem forms <<'P'
tff(a_type, type, a: $int).
tff(p_type, type, p: ($int * $int) > $o).
tff(q_type, type, q: $o).
tff(r_type, type, r: $int > $o).
tff(def, axiom, ! [X: $int] : (r(X) <=> (? [Y: $int] : p(X,Y) => q))).
tff(some, axiom, p(a,a)).
tff(goal, conjecture, ~ (~ q & r(a))).
P
right <<'P'
tff(w0_type, type, sK0: $int > $int).
tff(d0_type, type, sP0: $int > $o).
tff(f0, axiom, ! [X: $int] : (r(X) <=> (? [Y: $int] : p(X,Y) => q)), file('input', def)).
tff(f0_nnf, plain, ! [X: $int] : ((r(X) | (~ q & ? [Y: $int] : p(X,Y))) & ((q | ! [Z: $int] : ~ p(X,Z)) | ~ r(X))), inference(ennf_transformation, [status(thm)], [f0])).
tff(f0_sk, plain, ! [X: $int, Z: $int] : ((r(X) | (~ q & p(X,sK0(X)))) & ((q | ~ p(X,Z)) | ~ r(X))), inference(skolemisation, [status(esa), new_symbols(skolem, [sK0])], [f0_nnf])).
tff(c0, plain, ! [X: $int, Z: $int] : (~ r(X) | q | ~ p(X,Z)), inference(cnf_transformation, [status(thm)], [f0_sk])).
tff(f1, axiom, p(a,a), file('input', some)).
tff(f2, conjecture, ~ (~ q & r(a)), file('input', goal)).
tff(f2_neg, negated_conjecture, ~ ~ (~ q & r(a)), inference(negated_conjecture, [status(cth)], [f2])).
tff(f2_nnf, plain, (r(a) & ~ q), inference(nnf_transformation, [status(thm)], [f2_neg])).
tff(c1, plain, r(a), inference(cnf_transformation, [status(thm)], [f2_nnf])).
tff(c2, plain, ~ q, inference(cnf_transformation, [status(thm)], [f2_nnf])).
tff(d0, plain, ! [X: $int] : (sP0(X) <=> ! [Z: $int] : ~ p(X,Z)), introduced(definition, [new_symbols(naming, [sP0])])).
tff(d0_half, plain, ! [X: $int] : (sP0(X) => ! [Z: $int] : ~ p(X,Z)), inference(definition_half, [status(thm)], [d0])).
tff(c3, plain, ! [X: $int, Z: $int] : (~ sP0(X) | ~ p(X,Z)), inference(cnf_transformation, [status(thm)], [d0_half])).
tff(s0, plain, ~ sP0(a), inference(resolution, [status(thm)], [c3, f1])).
tff(s1, plain, (q | ~ p(a,a)), inference(resolution, [status(thm)], [c0, c1])).
tff(s2, plain, q, inference(resolution, [status(thm)], [s1, f1])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s2, c2, s0])).
P
wrong sign '((q | ! \[Z' '((~ q | ! [Z'
wrong lost '(r(X) | (~ q \& ? \[Y: $int\] : p(X,Y)))' '(r(X) | ? [Y: $int] : p(X,Y))'
wrong half '(sP0(X) => ! ' '(~ sP0(X) => ! '
wrong name 'definition_half, \[status(thm)\], \[d0\]' 'definition_half, [status(thm)], [c0]'

# --- an equivalence and a denied one in one conjunction ----------------------

problem signs <<'P'
tff(p_type, type, p: $int > $o).
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(same, axiom, ! [X: $int] : (q(X) <=> r(X))).
tff(goal, conjecture, ! [X: $int] : ((p(X) <=> q(X)) => (p(X) <=> r(X)))).
P
right <<'P'
tff(w0_type, type, sK0: $int).
tff(f0, axiom, ! [X: $int] : (q(X) <=> r(X)), file('input', same)).
tff(c0, plain, ! [X0: $int] : (~ q(X0) | r(X0)), inference(cnf_transformation, [status(thm)], [f0])).
tff(c1, plain, ! [X0: $int] : (q(X0) | ~ r(X0)), inference(cnf_transformation, [status(thm)], [f0])).
tff(f1, conjecture, ! [X: $int] : ((p(X) <=> q(X)) => (p(X) <=> r(X))), file('input', goal)).
tff(f1_neg, negated_conjecture, ~ ! [X: $int] : ((p(X) <=> q(X)) => (p(X) <=> r(X))), inference(negated_conjecture, [status(cth)], [f1])).
tff(f1_nnf, plain, ? [X: $int] : (((~ p(X) | q(X)) & (p(X) | ~ q(X))) & ((p(X) & ~ r(X)) | (~ p(X) & r(X)))), inference(nnf_transformation, [status(thm)], [f1_neg])).
tff(f1_sk, plain, (((~ p(sK0) | q(sK0)) & (p(sK0) | ~ q(sK0))) & ((p(sK0) & ~ r(sK0)) | (~ p(sK0) & r(sK0)))), inference(skolemisation, [status(esa), new_symbols(skolem, [sK0])], [f1_nnf])).
tff(c2, plain, (~ p(sK0) | q(sK0)), inference(cnf_transformation, [status(thm)], [f1_sk])).
tff(c3, plain, (p(sK0) | ~ q(sK0)), inference(cnf_transformation, [status(thm)], [f1_sk])).
tff(c4, plain, (p(sK0) | r(sK0)), inference(cnf_transformation, [status(thm)], [f1_sk])).
tff(c5, plain, (~ p(sK0) | ~ r(sK0)), inference(cnf_transformation, [status(thm)], [f1_sk])).
tff(s0, plain, (p(sK0) | q(sK0)), inference(resolution, [status(thm)], [c4, c1])).
tff(s1, plain, p(sK0), inference(resolution, [status(thm)], [s0, c3])).
tff(s2, plain, q(sK0), inference(resolution, [status(thm)], [c2, s1])).
tff(s3, plain, r(sK0), inference(resolution, [status(thm)], [c0, s2])).
tff(s4, plain, ~ p(sK0), inference(resolution, [status(thm)], [c5, s3])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s4, s1])).
P
wrong clauses '((p(X) \& ~ r(X)) | (~ p(X) \& r(X)))), inf' '((p(X) \& ~ r(X)) \& (~ p(X) \& r(X)))), inf'
wrong cases '((p(X) \& ~ r(X)) | (~ p(X) \& r(X)))), inf' '((p(X) \& r(X)) | (~ p(X) \& ~ r(X)))), inf'

# --- names of a definitional clausification, one inside another --------------

problem named <<'P'
tff(p_type, type, p: ($int * $int) > $o).
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(all, axiom, ! [X: $int, Y: $int] : (q(X) | (p(X,Y) & (r(Y) | (p(Y,X) & q(Y)))))).
tff(zero, axiom, ~ q(0)).
tff(one, axiom, ~ r(1)).
tff(goal, conjecture, p(1,0)).
P
right <<'P'
tff(d0_type, type, def0: $int > $o).
tff(d1_type, type, def1: ($int * $int) > $o).
tff(f0, axiom, ! [X: $int, Y: $int] : (q(X) | (p(X,Y) & (r(Y) | (p(Y,X) & q(Y))))), file('input', all)).
tff(n0, plain, ! [X: $int] : (def0(X) <=> ! [Y: $int] : (p(X,Y) & (r(Y) | (p(Y,X) & q(Y))))), introduced(definition, [new_symbols(naming, [def0])])).
tff(n1, plain, ! [X: $int, Y: $int] : (def1(X,Y) <=> (p(Y,X) & q(Y))), introduced(definition, [new_symbols(naming, [def1])])).
tff(c0, plain, ! [X0: $int] : (q(X0) | def0(X0)), inference(cnf_transformation, [status(thm)], [f0, n0])).
tff(c1, plain, ! [X0: $int, X1: $int] : (~ def0(X0) | r(X1) | def1(X0,X1)), inference(cnf_transformation, [status(thm)], [f0, n0, n1])).
tff(c2, plain, ! [X0: $int, X1: $int] : (~ def1(X0,X1) | p(X1,X0)), inference(cnf_transformation, [status(thm)], [f0, n1])).
tff(c3, plain, ! [X0: $int] : $true, inference(cnf_transformation, [status(thm)], [f0, n0])).
tff(f1, axiom, ~ q(0), file('input', zero)).
tff(f2, axiom, ~ r(1), file('input', one)).
tff(f3, conjecture, p(1,0), file('input', goal)).
tff(f3_neg, negated_conjecture, ~ p(1,0), inference(negated_conjecture, [status(cth)], [f3])).
tff(s0, plain, def0(0), inference(resolution, [status(thm)], [c0, f1])).
tff(s1, plain, ! [X0: $int] : (~ def0(X0) | def1(X0,1)), inference(resolution, [status(thm)], [c1, f2])).
tff(s2, plain, def1(0,1), inference(resolution, [status(thm)], [s0, s1])).
tff(s3, plain, p(1,0), inference(resolution, [status(thm)], [c2, s2])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s3, f3_neg])).
P
wrong turned '| def1(X0,X1)' '| def1(X1,X0)'
wrong lost '(q(X0) | def0(X0))' 'def0(X0)'
wrong uncited '\[f0, n0, n1\]' '[f0, n0]'
wrong inner '(def1(X,Y) <=> (p(Y,X) \& q(Y)))' '(def1(X,Y) <=> (p(X,Y) \& q(Y)))'
wrong some '<=> ! \[Y: ' '<=> ? [Y: '
wrong bound '! \[X0: $int\] : (q(X0) | def0(X0))' '! [X0: $int] : (q(X0) | ! [X0: $int] : def0(X0))'

# --- a clause written with names for its terms, one inside another ------------

problem folding <<'P'
tff(s_type, type, s: $tType).
tff(a_type, type, a: s).
tff(n_type, type, n: s).
tff(k_type, type, k: $int).
tff(f_type, type, f: (s * $int) > s).
tff(g_type, type, g: s > s).
tff(h_type, type, h: (s * s) > s).
tff(p_type, type, p: (s * s * $int) > $o).
tff(all, axiom, ! [X: $int] : (p(g(f(a,X)),h(g(a),g(g(a))),$sum(X,k)) | $less(X,0) | n = a)).
tff(same, axiom, k = 0).
tff(other, axiom, n != a).
tff(goal, conjecture, p(g(f(a,1)),h(g(a),g(g(a))),1)).
P
right <<'P'
tff(d1_type, type, sF1: $int > s).
tff(d2_type, type, sF2: $int > s).
tff(d3_type, type, sF3: s).
tff(d4_type, type, sF4: s).
tff(d5_type, type, sF5: s).
tff(d6_type, type, sF6: $int > $int).
tff(c0, axiom, ! [X: $int] : (p(g(f(a,X)),h(g(a),g(g(a))),$sum(X,k)) | $less(X,0) | n = a), file('input', all)).
tff(c1, axiom, k = 0, file('input', same)).
tff(c2, axiom, n != a, file('input', other)).
tff(d1, plain, ! [X: $int] : f(a,X) = sF1(X), introduced(definition, [new_symbols(definition, [sF1])])).
tff(d2, plain, ! [X: $int] : g(sF1(X)) = sF2(X), introduced(definition, [new_symbols(definition, [sF2])])).
tff(d3, plain, g(a) = sF3, introduced(definition, [new_symbols(definition, [sF3])])).
tff(d4, plain, g(sF3) = sF4, introduced(definition, [new_symbols(definition, [sF4])])).
tff(d5, plain, h(sF3,sF4) = sF5, introduced(definition, [new_symbols(definition, [sF5])])).
tff(d6, plain, ! [X: $int] : $sum(X,0) = sF6(X), introduced(definition, [new_symbols(definition, [sF6])])).
tff(s0, plain, ! [X0: $int] : (p(sF2(X0),sF5,sF6(X0)) | $less(X0,0) | a = n), inference(definition_folding, [status(thm)], [c0, c1, d1, d2, d3, d4, d5, d6])).
tff(s1, plain, ! [X0: $int] : (p(sF2(X0),sF5,sF6(X0)) | $less(X0,0)), inference(resolution, [status(thm)], [s0, c2])).
tff(f3, conjecture, p(g(f(a,1)),h(g(a),g(g(a))),1), file('input', goal)).
tff(f3_neg, negated_conjecture, ~ p(g(f(a,1)),h(g(a),g(g(a))),1), inference(negated_conjecture, [status(cth)], [f3])).
tff(c3, plain, ~ p(g(f(a,1)),h(g(a),g(g(a))),1), inference(cnf_transformation, [status(thm)], [f3_neg])).
tff(s2, plain, ~ p(sF2(1),sF5,1), inference(definition_folding, [status(thm)], [c3, d1, d2, d3, d4, d5])).
tff(s3, plain, sF6(1) = 1, inference(definition_unfolding, [status(thm)], [d6])).
tff(s4, plain, ~ p(sF2(1),sF5,sF6(1)), inference(demodulation, [status(thm)], [s2, s3])).
tff(end, plain, $false, inference(resolution, [status(thm)], [s1, s4])).
P
wrong inner '(p(sF2(X0),sF5,sF6(X0)) | $less(X0,0) | a = n)' '(p(sF1(X0),sF5,sF6(X0)) | $less(X0,0) | a = n)'
wrong constant '(p(sF2(X0),sF5,sF6(X0)) | $less(X0,0) | a = n)' '(p(sF2(X0),sF4,sF6(X0)) | $less(X0,0) | a = n)'
wrong uncited '\[c0, c1, d1, d2, d3, d4, d5, d6\]' '[c0, d1, d2, d3, d4, d5, d6]'
wrong number '\[s2, s3\]' '[s2, d5]'

# --- powers of an unknown -----------------------------------------------------

problem powers <<'P'
tff(u_type, type, u: ($int * $int) > $int).
tff(a_type, type, a: $int).
tff(square, axiom, ! [X: $int, Y: $int] : (u(X,Y) = $product(u($sum(X,-1),Y),u($sum(X,-1),Y)) | ~ $less(0,X))).
tff(fourth, axiom, ! [X: $int, Y: $int] : (u(X,Y) = $product($product(Y,Y),$product(Y,Y)) | X != 2)).
tff(goal, conjecture, u(3,a) = $product($product($product(a,a),$product(a,a)),$product($product(a,a),$product(a,a)))).
P
right <<'P'
tff(c0, axiom, ! [X: $int, Y: $int] : (u(X,Y) = $product(u($sum(X,-1),Y),u($sum(X,-1),Y)) | ~ $less(0,X)), file('input', square)).
tff(c1, axiom, ! [X: $int, Y: $int] : (u(X,Y) = $product($product(Y,Y),$product(Y,Y)) | X != 2), file('input', fourth)).
tff(p0, plain, ! [X: $int, Y: $int] : (u(X,Y) = $product($product($product(Y,Y),$product(Y,Y)),$product($product(Y,Y),$product(Y,Y))) | ~ $less(0,X) | $sum(X,-1) != 2), inference(superposition, [status(thm)], [c0, c1])).
tff(f2, conjecture, u(3,a) = $product($product($product(a,a),$product(a,a)),$product($product(a,a),$product(a,a))), file('input', goal)).
tff(f2_neg, negated_conjecture, u(3,a) != $product($product($product(a,a),$product(a,a)),$product($product(a,a),$product(a,a))), inference(negated_conjecture, [status(cth)], [f2])).
tff(c2, plain, u(3,a) != $product($product($product(a,a),$product(a,a)),$product($product(a,a),$product(a,a))), inference(cnf_transformation, [status(thm)], [f2_neg])).
tff(end, plain, $false, inference(resolution, [status(thm)], [p0, c2])).
P
wrong degree '^\(tff(p0.*\)$product($product(Y,Y),$product(Y,Y))) | ~' '\1$product($product(Y,Y),Y)) | ~'
wrong guard ' | \$sum(X,-1) != 2)' ')'

# --- an unknown that divides another one --------------------------------------

problem factor <<'P'
tff(fact_type, type, fact: $int > $int).
tff(r_type, type, r: $int).
tff(s_type, type, s: $int).
tff(t_type, type, t: $int).
tff(u_type, type, u: $int).
tff(goal, conjecture, ($less($sum(r,1),s) | u != $product(s,fact(r)) | ~ $less(r,s) | t != $sum(r,1) | fact($sum(r,1)) != $sum($product(r,fact(r)),fact(r)) | u = fact(t) | $product(s,fact($sum(t,-1))) != $product(t,fact($sum(t,-1))))).
P
right <<'P'
tff(l0, plain, ($less($sum(r,1),s) | u != $product(s,fact(r)) | ~ $less(r,s) | t != $sum(r,1) | fact($sum(r,1)) != $sum($product(r,fact(r)),fact(r)) | u = fact(t) | $product(s,fact($sum(t,-1))) != $product(t,fact($sum(t,-1)))), introduced(tautology, [arithmetic_lemma])).
tff(f0, conjecture, ($less($sum(r,1),s) | u != $product(s,fact(r)) | ~ $less(r,s) | t != $sum(r,1) | fact($sum(r,1)) != $sum($product(r,fact(r)),fact(r)) | u = fact(t) | $product(s,fact($sum(t,-1))) != $product(t,fact($sum(t,-1)))), file('input', goal)).
tff(n0, negated_conjecture, ~ ($less($sum(r,1),s) | u != $product(s,fact(r)) | ~ $less(r,s) | t != $sum(r,1) | fact($sum(r,1)) != $sum($product(r,fact(r)),fact(r)) | u = fact(t) | $product(s,fact($sum(t,-1))) != $product(t,fact($sum(t,-1)))), inference(negated_conjecture, [status(cth)], [f0])).
tff(end, plain, $false, inference(resolution, [status(thm)], [l0, n0])).
P

# --- one direction of an equivalence as a leaf --------------------------------

problem halves <<'P'
tff(p_type, type, p: $int > $o).
tff(q_type, type, q: $int > $o).
tff(both, axiom, ! [X: $int] : (p(X) <=> q(X))).
tff(have, axiom, p(3)).
tff(goal, conjecture, q(3)).
P
right <<'P'
tff(f0, axiom, ! [X: $int] : (p(X) => q(X)), file('input', both)).
tff(f1, axiom, p(3), file('input', have)).
tff(f2, conjecture, q(3), file('input', goal)).
tff(f3, negated_conjecture, ~ q(3), inference(negated_conjecture, [status(cth)], [f2])).
tff(end, plain, $false, inference(resolution, [status(thm)], [f0, f1, f3])).
P
wrong sign '(p(X) => q(X))' '(p(X) => ~ q(X))'
wrong other '(p(X) => q(X))' '(q(X) => p(X))'

problem goal_half <<'P'
tff(p_type, type, p: $o).
tff(q_type, type, q: $o).
tff(have, axiom, q).
tff(goal, conjecture, (p <=> q)).
P
{ echo "% SZS output start Proof for input"
  cat <<'P'
tff(f0, axiom, q, file('input', have)).
tff(f1, conjecture, (p => q), file('input', goal)).
tff(f2, negated_conjecture, ~ (p => q), inference(negated_conjecture, [status(cth)], [f1])).
tff(end, plain, $false, inference(resolution, [status(thm)], [f0, f2])).
P
  echo "% SZS output end Proof for input"; } > "$stage/goal_half/proof"
verdict goal_half Unknown

# --- facts of the arithmetic functions ----------------------------------------

# lemma NAME FORMULA WANT: whether FORMULA holds for all a, b (integers), r, s
# (reals) and u, v (rationals)
lemma() {
  mkdir "$stage/$1"
  cat > "$stage/$1/input" <<P
tff(a_type, type, a: \$int).
tff(b_type, type, b: \$int).
tff(r_type, type, r: \$real).
tff(s_type, type, s: \$real).
tff(u_type, type, u: \$rat).
tff(v_type, type, v: \$rat).
tff(goal, conjecture, $2).
P
  cat > "$stage/$1/proof" <<P
% SZS output start Proof for input
tff(l0, plain, $2, introduced(tautology, [arithmetic_lemma])).
tff(f0, conjecture, $2, file('input', goal)).
tff(n0, negated_conjecture, ~ $2, inference(negated_conjecture, [status(cth)], [f0])).
tff(end, plain, \$false, inference(resolution, [status(thm)], [l0, n0])).
% SZS output end Proof for input
P
  verdict "$1" "$3"
}
lemma square        '(~ $less($product(a,a),0))' VerifiedGood
lemma square_one    '(~ $less($product(a,a),1))' Unknown
lemma parity        '($sum(a,a) != $sum($sum(b,b),1))' VerifiedGood
lemma parity_real   '($sum(r,r) != $sum($sum(s,s),1.0))' Unknown
lemma floor_low     '(~ $less(r,$floor(r)))' VerifiedGood
lemma floor_strict  '($less($floor(r),r))' Unknown
lemma floor_high    '($less(r,$sum($floor(r),1.0)))' VerifiedGood
lemma floor_half    '($less(r,$sum($floor(r),0.5)))' Unknown
lemma ceiling_low   '(~ $less($ceiling(r),r))' VerifiedGood
lemma ceiling_wrong '(~ $less(r,$ceiling(r)))' Unknown
lemma whole         '($is_int($to_real(a)))' VerifiedGood
lemma not_whole     '($is_int(r))' Unknown
lemma quotient      '($product($quotient(r,2.0),2.0) = r)' VerifiedGood
lemma quotient_zero '($product($quotient(r,s),s) = r)' Unknown
lemma quotient_int  '($product($quotient(a,2),2) = a)' Unknown
lemma quotient_free '(s = 0.0 | $product($quotient(r,s),s) = r)' VerifiedGood
lemma remainder     '(~ $less($remainder_e(a,3),0))' VerifiedGood
lemma remainder_t   '(~ $less($remainder_t(a,3),0))' Unknown
lemma remainder_max '($less($remainder_e(a,3),3))' VerifiedGood
lemma remainder_low '($less($remainder_e(a,3),2))' Unknown
lemma divided       '($product(3,$quotient_f(a,3)) = a)' Unknown
lemma divided_sum   '($sum($product(3,$quotient_f(a,3)),$remainder_f(a,3)) = a)' VerifiedGood
lemma negative      '($quotient_f(-7,2) = -4)' VerifiedGood
lemma negative_t    '($quotient_t(-7,2) = -4)' Unknown
lemma negative_e    '($quotient_e(-7,-2) = 4)' VerifiedGood
lemma gap           '($less(a,b) | ~ $less(a,$sum(b,1)) | a = b)' VerifiedGood
lemma gap_rational  '($less(u,v) | ~ $less(u,$sum(v,1/1)) | u = v)' Unknown
lemma product_sign  '($less(0,a) | ~ $less(0,$product(a,b)) | $less(b,0))' VerifiedGood
lemma product_wrong '($less(0,a) | ~ $less(0,$product(a,b)) | $less(0,b))' Unknown
lemma truncated     '($truncate(-2.5) = -2.0)' VerifiedGood
lemma truncated_not '($truncate(-2.5) = -3.0)' Unknown
lemma truncated_up  '($truncate(r) != 0.5)' VerifiedGood
lemma rounded       '($round(2.4) = 2.0)' VerifiedGood
lemma rounded_not   '($round(2.6) = 2.0)' Unknown

exit "$bad"
