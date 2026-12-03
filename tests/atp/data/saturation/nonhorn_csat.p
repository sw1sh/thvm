%------------------------------------------------------------------------------
% File     : nonhorn_csat.p
% Domain   : Saturation
% Problem  : A non-Horn conjecture that does not follow
% Status   : CounterSatisfiable
%------------------------------------------------------------------------------
fof(p_or_q, axiom, p(a) | q(a)).
fof(q_s, axiom, ![X]: (q(X) => s(f(X)))).
fof(not_s_a, axiom, ~s(a)).
fof(p_a, conjecture, p(a)).
%------------------------------------------------------------------------------
