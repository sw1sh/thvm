%------------------------------------------------------------------------------
% File     : two_sorts_theorem.p
% Domain   : Typed first-order (TF0)
% Problem  : A union of singletons absorbs the singleton of the unit
% English  : single is a homomorphism from (elem, op) into (set, union);
%            e is a left unit of op, so single(X) u single(e) = single(X).
% Status   : Theorem
% Comments : elem is nonmonotonic (X is a whole side of op(e,X) = X), so
%            the erasure tags it; the conjecture's binder is existential
%            after negation and gets the fixed-point guard.
%------------------------------------------------------------------------------
tff(elem_type, type, elem: $tType).
tff(set_type, type, set: $tType).
tff(e_decl, type, e: elem).
tff(op_decl, type, op: (elem * elem) > elem).
tff(single_decl, type, single: elem > set).
tff(union_decl, type, union: (set * set) > set).
tff(left_unit, axiom, ![X: elem]: op(e, X) = X).
tff(union_comm, axiom, ![S: set, T: set]: union(S, T) = union(T, S)).
tff(single_hom, axiom,
    ![X: elem, Y: elem]: union(single(X), single(Y)) = single(op(X, Y))).
tff(absorb, conjecture, ![X: elem]: union(single(X), single(e)) = single(X)).
%------------------------------------------------------------------------------
