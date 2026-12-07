%------------------------------------------------------------------------------
% File     : not_theorem.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A positive integer above one
% English  : Every integer above 0 is above 1: false for 1.
% Status   : CounterSatisfiable
% Comments : FindProof must not prove it, and the exact pure-arithmetic
%            countermodel search certifies CounterSatisfiable via X = 1.
%------------------------------------------------------------------------------
tff(positive_above_one, conjecture,
    ! [X: $int] : ( $less(0,X) => $less(1,X) ) ).
%------------------------------------------------------------------------------
