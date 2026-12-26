% Satisfiable. p and q occur with a and d alone, r and s with b and c: the
% first formula holds at b because it is read at a.
fof(pq, axiom, ![X] : (p(X) | q(X))).
fof(pa, axiom, ~p(a)).
fof(qd, axiom, ~q(d)).
fof(rb, axiom, r(b)).
fof(rs, axiom, ![X] : (r(X) => s(X))).
fof(sc, axiom, ~s(c)).
