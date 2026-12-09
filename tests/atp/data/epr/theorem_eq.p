% A symmetric, transitive relation and an equation between constants:
% the conjecture needs instances of both axioms and equality substitution.
fof(sym, axiom, ![X, Y] : (r(X, Y) => r(Y, X))).
fof(trans, axiom, ![X, Y, Z] : ((r(X, Y) & r(Y, Z)) => r(X, Z))).
fof(rab, axiom, r(a, b)).
fof(bc, axiom, b = c).
fof(goal, conjecture, (r(c, a) & r(a, a))).
