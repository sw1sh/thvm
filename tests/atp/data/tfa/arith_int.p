%------------------------------------------------------------------------------
% File     : arith_int.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : An integer function applied to a numeral
% Status   : Theorem
% Comments : The instance f(1) = 1 + 1 is not ground in the input; the
%            numeral fact 1 + 1 = 2 closes it.
%------------------------------------------------------------------------------
tff(f_decl, type, f: $int > $int).
tff(f_succ, axiom, ![X: $int]: f(X) = $sum(X, 1)).
tff(f_two, conjecture, f(1) = 2).
%------------------------------------------------------------------------------
