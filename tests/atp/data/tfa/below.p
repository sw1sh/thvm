%------------------------------------------------------------------------------
% File     : below.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A rational below -13/4
% Status   : Theorem
% Comments : The shape of ARI201_1: only $less occurs, and the order has no
%            least element only through the group axioms, so a comparison
%            alone must bring them.
%------------------------------------------------------------------------------
tff(below, conjecture, ? [X: $rat] : $less(X, -13/4)).
%------------------------------------------------------------------------------
