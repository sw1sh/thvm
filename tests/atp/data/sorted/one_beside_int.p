% Status : CounterSatisfiable
% The one element of sort a must not rewrite an integer.
tff(a_t,type, a: $tType ).
tff(p,type, p: $int > $o ).
tff(k,type, k: a ).
tff(one,axiom, ! [X: a] : X = k ).
tff(p1,axiom, p(1) ).
tff(goal,conjecture, p(2) ).
