% next is a fact predicate: the step clause is grounded at its facts only.
cnf(n1, axiom, next(s0, s1)).
cnf(n2, axiom, next(s1, s2)).
cnf(n3, axiom, next(s2, s3)).
cnf(step, axiom, (~next(X, Y) | ~p(X) | p(Y))).
cnf(init, axiom, p(s0)).
cnf(goal, negated_conjecture, ~p(s3)).
