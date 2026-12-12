cnf(sp, axiom, (~s(X) | ~p(X))).
cnf(tq, axiom, (~t(X) | q(X))).
cnf(ur, axiom, (~u(X) | ~r(X))).
cnf(s, axiom, s(X)).
cnf(t, axiom, t(X)).
cnf(u, axiom, u(X)).
cnf(goal, negated_conjecture, (p(a) | ~q(b) | r(c))).
