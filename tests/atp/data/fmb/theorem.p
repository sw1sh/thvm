% Theorem: the conjecture holds in every model, so no model may be claimed.
fof(rule, axiom, ! [X] : (p(X) => q(f(X)))).
fof(fact, axiom, p(a)).
fof(link, axiom, ! [X] : (q(X) => r(X, a))).
fof(goal, conjecture, ? [Y] : r(Y, a)).
