% Satisfiable, smallest model of size 2: p tells a and b apart.
cnf(p_a, axiom, p(a)).
cnf(not_p_b, axiom, ~ p(b)).
cnf(q_or, axiom, q(X) | ~ p(X)).
