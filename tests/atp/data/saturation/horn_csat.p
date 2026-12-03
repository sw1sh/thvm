%------------------------------------------------------------------------------
% File     : horn_csat.p
% Domain   : Saturation
% Problem  : The FOF form of horn_sat.p: a conjecture that does not follow
% Status   : CounterSatisfiable
%------------------------------------------------------------------------------
fof(p_a, axiom, p(a)).
fof(p_q, axiom, ![X]: (p(X) => q(f(X)))).
fof(q_a, conjecture, q(a)).
%------------------------------------------------------------------------------
