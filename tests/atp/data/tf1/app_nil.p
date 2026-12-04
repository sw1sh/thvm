%------------------------------------------------------------------------------
% File     : app_nil.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : Appending the empty list on the left
% Status   : Theorem
% Comments : L is a whole side of an equation, so it is tagged with its type,
%            tag(list(A), L); the proof needs the tag axiom of nil.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(app_decl, type, app: !>[A: $tType]: (list(A) * list(A)) > list(A)).
tff(app_nil, axiom, ![A: $tType, L: list(A)]: app(A, nil(A), L) = L).
tff(app_nil_nil, conjecture, ![A: $tType]: app(A, nil(A), nil(A)) = nil(A)).
%------------------------------------------------------------------------------
