%------------------------------------------------------------------------------
% File     : exists_sum.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Some integer plus 3 is 10
% Status   : Theorem
% Comments : The witness 10 + -3 comes from the group axioms and the
%            numeral facts (-3 is the negation of 3).
%------------------------------------------------------------------------------
tff(exists_sum, conjecture, ? [X: $int] : $sum(X,3) = 10 ).
%------------------------------------------------------------------------------
