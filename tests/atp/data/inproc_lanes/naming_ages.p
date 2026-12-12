fof(named, axiom, ![X]: (r(X) <=> ((s(X) <=> u(X)) <=> (v(X) <=> w(X))))).
fof(first, axiom, ![X]: (p(X) => q(X))).
fof(second, axiom, ![X]: (q(X) => r(X))).
fof(unreached, axiom, ![X]: (t(X) | ~t(f(X)))).
fof(goal, conjecture, p(c) => r(c)).
