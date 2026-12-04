%------------------------------------------------------------------------------
% File     : bool_vars.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : Some truth value implies every truth value
% Status   : Theorem
% Comments : The shape of SYO204_8: $o variables in formula position.  Only
%            the axioms of the sort for $o (two values, distinct) prove it.
%------------------------------------------------------------------------------
tff(some_implies_all, conjecture, ? [X: $o] : ! [Y: $o] : (X => Y)).
%------------------------------------------------------------------------------
