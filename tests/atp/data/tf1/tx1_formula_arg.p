%------------------------------------------------------------------------------
% File     : tx1_formula_arg.p
% Domain   : Typed first-order with FOOL, polymorphic (TX1)
% Problem  : A formula as the argument of a predicate, over a list type
% Status   : Theorem
% Comments : TX1 is not supported: FindProof gives up.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(p_decl, type, p: $o > $o).
tff(ax, axiom, ![A: $tType]: p(nil(A) = nil(A))).
tff(goal, conjecture, p($true)).
%------------------------------------------------------------------------------
