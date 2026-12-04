%------------------------------------------------------------------------------
% File     : card_list.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : One-element list types do not collapse a two-element type
% Status   : CounterSatisfiable
% Comments : Every list type has one element, b has two.  Erasing the types,
%            with or without the type arguments, makes everything equal to
%            nil(b) and proves the conjecture; the tag on L keeps the list
%            types apart, so no prover may say Theorem.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(b_type, type, b: $tType).
tff(b1_decl, type, b1: b).
tff(b2_decl, type, b2: b).
tff(one_list, axiom, ![A: $tType, L: list(A)]: L = nil(A)).
tff(b_two, axiom, b1 != b2).
tff(collapse, conjecture, b1 = b2).
%------------------------------------------------------------------------------
