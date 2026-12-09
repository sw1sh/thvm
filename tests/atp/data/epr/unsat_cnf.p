% Non-Horn and unsatisfiable only through the instances at b.
cnf(pq, axiom, (p(X) | q(X))).
cnf(pr, axiom, (~p(X) | r(X, a))).
cnf(qr, axiom, (~q(X) | r(X, a))).
cnf(nr, axiom, ~r(b, Y)).
