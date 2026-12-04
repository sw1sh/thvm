%------------------------------------------------------------------------------
% File     : card_bool.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : A one-element sort beside the two truth values
% Status   : CounterSatisfiable
% Comments : Erasing s and the sort for $o without tags gives one universe
%            that must have one element and two, which proves q: a Theorem
%            here is unsound.
%------------------------------------------------------------------------------
tff(s_type, type, s: $tType).
tff(q_type, type, q: $o).
tff(f_type, type, f: $o > s).
tff(one, axiom, ! [X: s, Y: s] : X = Y).
tff(two, axiom, ! [P: $o] : f(P) = f(~ P)).
tff(goal, conjecture, q).
%------------------------------------------------------------------------------
