%------------------------------------------------------------------------------
% File     : horn_sat.p
% Domain   : Saturation
% Problem  : A Horn set whose ifeq encoding the completion saturates
% English  : p(a) and p(X) => q(f(X)) leave q(a) open; f(a) differs from
%            a, so no one-element model answers first.
% Status   : Satisfiable
%------------------------------------------------------------------------------
cnf(p_a, axiom, p(a)).
cnf(p_q, axiom, ~p(X) | q(f(X))).
cnf(not_q_a, negated_conjecture, ~q(a)).
%------------------------------------------------------------------------------
