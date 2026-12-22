% Status : CounterSatisfiable
% X = Y may hold for all X, Y of sort a, so it cannot be dropped as arithmetic would.
tff(a_t,type, a: $tType ).
tff(f,type, f: a > $int ).
tff(g,type, g: $int > a ).
tff(one,axiom, ! [X: a,Y: a] : ( X = Y | f(X) = 3 ) ).
tff(goal,conjecture, f(g(1)) = 3 ).
