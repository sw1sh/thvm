fof(side, axiom, ![X]: (p(X) | f(X)=X)).
fof(trigger, axiom, (ready(g(g(g(g(g(a)))))) | p(a))).
fof(target, axiom, (ready(g(g(g(g(g(a)))))) => q(h(f(a))))).
fof(forward, axiom, (p(a) => q(h(a)))).
fof(back, axiom, (q(h(a)) => p(a))).
fof(goal, conjecture, (p(a) & q(h(a)))).
