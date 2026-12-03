%------------------------------------------------------------------------------
% File     : list_append.p
% Domain   : Typed first-order (TF0)
% Problem  : Appending two concrete lists
% English  : With app(nil, L) = L and app(cons(X, L), M) = cons(X, app(L, M)),
%            [a, b] ++ [c] = [a, b, c].
% Status   : Theorem
% Comments : The elements are of the default sort $i.  list is nonmonotonic
%            (L is a whole side of app(nil, L) = L): the erased problem is
%            unit equality with tag_list.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType).
tff(nil_decl, type, nil: list).
tff(cons_decl, type, cons: ($i * list) > list).
tff(app_decl, type, app: (list * list) > list).
tff(a_decl, type, a: $i).
tff(b_decl, type, b: $i).
tff(c_decl, type, c: $i).
tff(app_nil, axiom, ![L: list]: app(nil, L) = L).
tff(app_cons, axiom,
    ![X: $i, L: list, M: list]: app(cons(X, L), M) = cons(X, app(L, M))).
tff(append_ab_c, conjecture,
    app(cons(a, cons(b, nil)), cons(c, nil)) = cons(a, cons(b, cons(c, nil)))).
%------------------------------------------------------------------------------
