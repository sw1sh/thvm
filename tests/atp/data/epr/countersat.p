% p fails at b: a model of the axioms and the negated conjecture has two
% or three elements.
fof(pq, axiom, ![X] : (p(X) | q(X))).
fof(ab, axiom, a != b).
fof(pa, axiom, p(a)).
fof(qb, axiom, ~p(b)).
fof(goal, conjecture, ![X] : p(X)).
