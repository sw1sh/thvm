%------------------------------------------------------------------------------
% File     : not_theorem.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A positive integer above one
% English  : Every integer above 0 is above 1: false for 1.
% Status   : CounterSatisfiable
% Comments : FindProof must not prove it, and must not claim
%            CounterSatisfiable either: its theory axioms are incomplete.
%------------------------------------------------------------------------------
tff(positive_above_one, conjecture,
    ! [X: $int] : ( $less(0,X) => $less(1,X) ) ).
%------------------------------------------------------------------------------
