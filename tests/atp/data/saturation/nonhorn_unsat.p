%------------------------------------------------------------------------------
% File     : nonhorn_unsat.p
% Domain   : Saturation
% Problem  : Both cases of p(a) | q(a) give r(a)
% Status   : Unsatisfiable
%------------------------------------------------------------------------------
cnf(p_or_q, axiom, p(a) | q(a)).
cnf(p_r, axiom, ~p(X) | r(X)).
cnf(q_r, axiom, ~q(X) | r(X)).
cnf(not_r_a, negated_conjecture, ~r(a)).
%------------------------------------------------------------------------------
