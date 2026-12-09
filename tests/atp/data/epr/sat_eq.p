% Satisfiable only with a = c: the model's classes are {a, c} and {b}.
fof(abc, axiom, (a = b | a = c)).
fof(pa, axiom, p(a)).
fof(pb, axiom, ~p(b)).
fof(pq, axiom, ![X] : (p(X) => q(X))).
fof(qc, axiom, ![X] : (q(X) => (X = a | X = c))).
