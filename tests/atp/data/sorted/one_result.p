% Status : Theorem
% One element in the result sort.
tff(a_t,type, a: $tType ).
tff(b_t,type, b: $tType ).
tff(f,type, f: a > b ).
tff(two,axiom, ? [X: b] : ! [Y: b] : Y = X ).
tff(goal,conjecture, ! [X: a,Y: a] : f(X) = f(Y) ).
