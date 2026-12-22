% The numbers q reaches are odd and those r reaches are even, so the
% conjecture has a countermodel.
tff(q_type, type, q: $int > $o).
tff(r_type, type, r: $int > $o).
tff(q1, axiom, q(1)).
tff(r0, axiom, r(0)).
tff(q_step, axiom, ! [X: $int] : (q(X) => q($sum(X, 2)))).
tff(r_step, axiom, ! [X: $int] : (r(X) => r($sum(X, 2)))).
tff(meet, conjecture, ? [X: $int] : (q(X) & r(X))).
