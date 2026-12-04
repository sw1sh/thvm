%------------------------------------------------------------------------------
% File     : not_all_true.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : Every truth value holds
% Status   : CounterSatisfiable
% Comments : False: $false is a truth value.  A Theorem here is unsound.
%------------------------------------------------------------------------------
tff(all_true, conjecture, ! [X: $o] : X).
%------------------------------------------------------------------------------
