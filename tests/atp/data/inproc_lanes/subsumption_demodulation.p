fof(side, axiom, ![X]: (p(X) | f(X)=X)).
fof(target, axiom, (p(a) | q(h(f(a))))).
fof(forward, axiom, (p(a) => q(h(a)))).
fof(back, axiom, (q(h(a)) => p(a))).
fof(goal, conjecture, (p(a) & q(h(a)))).
