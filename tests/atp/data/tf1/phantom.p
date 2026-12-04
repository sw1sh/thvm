%------------------------------------------------------------------------------
% File     : phantom.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : A constant indexed by a type it does not mention
% Status   : CounterSatisfiable
% Comments : size(a) and size(b) are two constants.  Dropping the type
%            arguments makes them one and proves zero = one, so the type
%            arguments must stay.  The translation is unit equality and
%            saturates; that is no model of the problem, so FindProof must
%            neither say Theorem nor claim a model.
%------------------------------------------------------------------------------
tff(a_type, type, a: $tType).
tff(b_type, type, b: $tType).
tff(size_decl, type, size: !>[A: $tType]: $i).
tff(zero_decl, type, zero: $i).
tff(one_decl, type, one: $i).
tff(size_a, axiom, size(a) = zero).
tff(size_b, axiom, size(b) = one).
tff(goal, conjecture, zero = one).
%------------------------------------------------------------------------------
