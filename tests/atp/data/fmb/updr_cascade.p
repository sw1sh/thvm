% CounterSatisfiable, smallest model of size 2.  The clause-level pure
% predicate cascade removes every clause: r is pure, then p, then q, then s.
% p and q occur with both polarities in the formulas, so only the cascade
% makes them constants: p true, q false.
fof(a1, axiom, ! [X] : (p(X) | q(X))).
fof(a2, axiom, ! [X] : (~p(X) | r(X))).
fof(a3, axiom, ~q(a) | s(a)).
fof(a4, axiom, ~s(b)).
fof(a5, axiom, a != b).
fof(goal, conjecture, s(a)).
