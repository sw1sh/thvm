%------------------------------------------------------------------------------
% File     : successor.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : An inflationary function at a successor
% English  : If f(X) > X for every integer X and 3 < a, then 4 < f(a + 1).
% Status   : Theorem
% Comments : Needs discreteness (3 < a gives 4 <= a), the order axioms and
%            the numeral fact 3 + 1 = 4.
%------------------------------------------------------------------------------
tff(a_decl, type, a: $int).
tff(f_decl, type, f: $int > $int).
tff(f_grows, axiom, ! [X: $int] : $greater(f(X),X) ).
tff(a_big, axiom, $less(3,a) ).
tff(f_at_successor, conjecture, $less(4,f($sum(a,1))) ).
%------------------------------------------------------------------------------
