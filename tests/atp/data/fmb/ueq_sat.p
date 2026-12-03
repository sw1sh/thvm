% Unit equality, Satisfiable: f is an involution that moves a (a model of
% size 2).  Unit-equality input skips the clausal front end; the builder
% reaches it through a forked child.
cnf(involution, axiom, f(f(X)) = X).
cnf(goal, negated_conjecture, f(a) != a).
