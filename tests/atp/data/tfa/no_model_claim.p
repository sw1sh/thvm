%------------------------------------------------------------------------------
% File     : no_model_claim.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Some integer differs from 1
% Status   : Theorem
% Comments : No arithmetic operation is left, so $int is translated as an
%            ordinary sort with 1 a constant, and the translation has a
%            one-element model.  That model is no model of the integers:
%            FindProof must not claim CounterSatisfiable.
%------------------------------------------------------------------------------
tff(other_than_one, conjecture, ? [X: $int] : X != 1 ).
%------------------------------------------------------------------------------
