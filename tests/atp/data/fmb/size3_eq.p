% CounterSatisfiable, smallest model of size 3: f is fixed-point free and
% of order three, so it is a 3-cycle.
fof(order_three, axiom, ! [X] : f(f(f(X))) = X).
fof(no_fixed_point, axiom, ! [X] : f(X) != X).
fof(start, axiom, r(c, f(c))).
fof(has_fixed_point, conjecture, ? [X] : f(X) = X).
