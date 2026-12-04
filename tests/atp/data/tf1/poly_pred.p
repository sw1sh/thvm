%------------------------------------------------------------------------------
% File     : poly_pred.p
% Domain   : Typed first-order, polymorphic (TF1)
% Problem  : List membership through a cons
% Status   : Theorem
% Comments : A polymorphic predicate, a monomorphic sort beside the type
%            constructor, and a conjecture at a ground type.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nat_type, type, nat: $tType).
tff(zero_decl, type, zero: nat).
tff(succ_decl, type, succ: nat > nat).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(cons_decl, type, cons: !>[A: $tType]: (A * list(A)) > list(A)).
tff(mem_decl, type, mem: !>[A: $tType]: (A * list(A)) > $o).
tff(mem_head, axiom, ![A: $tType, X: A, L: list(A)]: mem(A, X, cons(A, X, L))).
tff(mem_tail, axiom, ![A: $tType, X: A, Y: A, L: list(A)]:
    (mem(A, X, L) => mem(A, X, cons(A, Y, L)))).
tff(goal, conjecture,
    mem(nat, zero, cons(nat, succ(zero), cons(nat, zero, nil(nat))))).
%------------------------------------------------------------------------------
