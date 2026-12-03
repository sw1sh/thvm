%------------------------------------------------------------------------------
% File     : horn_unsat.p
% Domain   : Saturation
% Problem  : horn_sat.p with the goal the axioms do give
% Status   : Unsatisfiable
%------------------------------------------------------------------------------
cnf(p_a, axiom, p(a)).
cnf(p_q, axiom, ~p(X) | q(f(X))).
cnf(not_q_fa, negated_conjecture, ~q(f(a))).
%------------------------------------------------------------------------------
