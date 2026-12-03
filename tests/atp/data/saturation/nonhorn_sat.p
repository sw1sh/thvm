%------------------------------------------------------------------------------
% File     : nonhorn_sat.p
% Domain   : Saturation
% Problem  : A non-Horn set the clausal saturation decides
% English  : p(a) | q(a); p(a) would give r(a), which is false; q(a) forces
%            s(f(a)), and s(a) false keeps f(a) apart from a.  The model:
%            q(a), s(f(a)), nothing else.  The or-encoding has no case
%            split, so the equational lanes alone must not answer.
% Status   : Satisfiable
%------------------------------------------------------------------------------
cnf(p_or_q, axiom, p(a) | q(a)).
cnf(p_r, axiom, ~p(X) | r(X)).
cnf(not_r_a, axiom, ~r(a)).
cnf(q_s, axiom, ~q(X) | s(f(X))).
cnf(not_s_a, negated_conjecture, ~s(a)).
%------------------------------------------------------------------------------
