%------------------------------------------------------------------------------
% File     : no_model_claim.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Some integer differs from 1
% Status   : Theorem
% Comments : No arithmetic operation is left, so $int is translated as an
%            ordinary sort with 1 a constant.  A one-element model of that
%            sort is no model of the integers: FindProof must not claim
%            CounterSatisfiable.  The numerals are distinct, so 0 is a
%            witness and the conjecture is proved.
%------------------------------------------------------------------------------
tff(other_than_one, conjecture, ? [X: $int] : X != 1 ).
%------------------------------------------------------------------------------
