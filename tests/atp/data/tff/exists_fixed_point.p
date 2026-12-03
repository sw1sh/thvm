%------------------------------------------------------------------------------
% File     : exists_fixed_point.p
% Domain   : Typed first-order (TF0)
% Problem  : A property of some element of a one-element sort holds of a0
% English  : Sort a has exactly one element, so p(X) implies p(a0).
% Status   : Theorem
% Comments : The negated conjecture's witness for X must be a fixed point
%            of tag_a: without the guard tag_a(X) = X on the existential
%            binder the erased problem has a model and no proof exists.
%------------------------------------------------------------------------------
tff(a_type, type, a: $tType).
tff(b_type, type, b: $tType).
tff(a0_decl, type, a0: a).
tff(g_decl, type, g: a > b).
tff(p_decl, type, p: a > $o).
tff(q_decl, type, q: b > $o).
tff(a_one, axiom, ![X: a, Y: a]: X = Y).
tff(q_g, axiom, q(g(a0))).
tff(p_any, conjecture, ![X: a]: (p(X) => p(a0))).
%------------------------------------------------------------------------------
