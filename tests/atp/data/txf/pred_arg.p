%------------------------------------------------------------------------------
% File     : pred_arg.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : Equivalent formulas are equal arguments
% Status   : Theorem
% Comments : Each formula in term position is split out of its equation,
%            the two that are not literals named by fresh predicates.
%------------------------------------------------------------------------------
tff(p_type, type, p: $i > $o).
tff(q_type, type, q: $i > $o).
tff(f_type, type, f: $o > $i).
tff(p_iff_q, axiom, ! [X: $i] : (p(X) <=> q(X))).
tff(f_p_f_q, conjecture,
    ! [X: $i] : (f(p(X)) = f(q(X)) & f(p(X) & q(X)) = f(q(X) | p(X)))).
%------------------------------------------------------------------------------
