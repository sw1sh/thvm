%------------------------------------------------------------------------------
% File     : pigeon.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : Two of three truth values are equal
% Status   : Theorem
% Comments : Needs every element of the sort for $o to be one of the two
%            values: a translation without that axiom cannot prove it.
%------------------------------------------------------------------------------
tff(two_of_three, conjecture, ! [X: $o, Y: $o, Z: $o] : (X = Y | Y = Z | X = Z)).
%------------------------------------------------------------------------------
