%------------------------------------------------------------------------------
% File     : finite_sort.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A two-element sort does not decide an integer conjecture
% Status   : CounterSatisfiable
% Comments : Every element of sort a is c or d, a disjunction of equations
%            on a variable alone.  Arithmetic drops such equations on a
%            variable of an infinite domain (src/fol/arith.c); here the
%            sort is finite, the translation tags its variables, and
%            FindProof must not prove the conjecture.
%------------------------------------------------------------------------------
tff(a_type, type, a: $tType).
tff(c_type, type, c: a).
tff(d_type, type, d: a).
tff(p_type, type, p: a > $o).
tff(g_type, type, g: a > $int).
tff(two_values, axiom, ! [X: a] : ( p(X) => ( X = c | X = d ) )).
tff(all_p, axiom, ! [X: a] : p(X)).
tff(small, conjecture, $less(g(c), 3)).
%------------------------------------------------------------------------------
