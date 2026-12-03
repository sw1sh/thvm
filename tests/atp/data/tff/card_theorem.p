%------------------------------------------------------------------------------
% File     : card_theorem.p
% Domain   : Typed first-order (TF0)
% Problem  : Every map into a one-element sort is constant
% English  : Sort a has exactly one element, so f(b1) = f(b2) for any
%            f from b to a, though b1 and b2 differ.
% Status   : Theorem
% Comments : Needs the tag axiom tag_a(f(X)) = f(X) after erasure.
%------------------------------------------------------------------------------
tff(a_type, type, a: $tType).
tff(b_type, type, b: $tType).
tff(b1_decl, type, b1: b).
tff(b2_decl, type, b2: b).
tff(f_decl, type, f: b > a).
tff(a_one, axiom, ![X: a, Y: a]: X = Y).
tff(b_two, axiom, b1 != b2).
tff(constant_map, conjecture, f(b1) = f(b2)).
%------------------------------------------------------------------------------
