% Vampire's acc=on under THVM_FOL_VAVATAR (tests/atp/test_atp_avatar.c):
% a = b | c = d splits into two ground components, and acc names the
% ground units f(a) != f(b) and g(c) != g(d).  Congruence closure refutes
% each branch with them in the first model: the SAT clauses
% a != b | f(a) = f(b) and c != d | g(c) = g(d) close the theory before
% the first inference.
cnf(split, axiom, (a = b | c = d)).
cnf(fab, axiom, f(a) != f(b)).
cnf(gcd, axiom, g(c) != g(d)).
