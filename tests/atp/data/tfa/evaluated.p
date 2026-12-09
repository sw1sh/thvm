%------------------------------------------------------------------------------
% File     : evaluated.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Odd numbers by steps of two
% English  : p holds at 1 and is closed under adding 2, so it holds at 9.
% Status   : Theorem
% Comments : The refutation chains four instances of step, each of whose
%            conclusions has a sum the clausal engine evaluates
%            (src/fol/arith.c) before ~p(9) can resolve with it.
%------------------------------------------------------------------------------
tff(p_decl, type, p: $int > $o).
tff(step, axiom, ! [X: $int] : ( p(X) => p($sum(X, 2)) ) ).
tff(base, axiom, p(1)).
tff(goal, conjecture, p(9)).
%------------------------------------------------------------------------------
