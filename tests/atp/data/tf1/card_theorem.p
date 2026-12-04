%------------------------------------------------------------------------------
% File     : card_theorem.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : In one-element list types every cons is nil
% Status   : Theorem
% Comments : The axiom makes every list type a singleton, so L is tagged;
%            the proof goes through the tag axiom of cons, and the guard on
%            the existential binder of the second conjunct.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(cons_decl, type, cons: !>[A: $tType]: (A * list(A)) > list(A)).
tff(p_decl, type, p: !>[A: $tType]: list(A) > $o).
tff(one_list, axiom, ![A: $tType, L: list(A)]: L = nil(A)).
tff(some_p, axiom, ![A: $tType]: ?[L: list(A)]: p(A, L)).
tff(goal, conjecture, ![A: $tType, X: A]:
    (cons(A, X, nil(A)) = nil(A) & p(A, cons(A, X, cons(A, X, nil(A)))))).
%------------------------------------------------------------------------------
