%------------------------------------------------------------------------------
% File     : list_append.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : Appending a singleton to the empty list, at every element type
% Status   : Theorem
% Comments : Two polymorphic functions and a type variable bound in the
%            conjecture.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(cons_decl, type, cons: !>[A: $tType]: (A * list(A)) > list(A)).
tff(app_decl, type, app: !>[A: $tType]: (list(A) * list(A)) > list(A)).
tff(app_nil, axiom, ![A: $tType, L: list(A)]: app(A, nil(A), L) = L).
tff(app_cons, axiom, ![A: $tType, X: A, L: list(A), M: list(A)]:
    app(A, cons(A, X, L), M) = cons(A, X, app(A, L, M))).
tff(goal, conjecture, ![A: $tType, X: A, Y: A]:
    app(A, cons(A, X, nil(A)), cons(A, Y, nil(A))) = cons(A, X, cons(A, Y, nil(A)))).
%------------------------------------------------------------------------------
