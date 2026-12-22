% Status : Theorem
% The one element of sort a rewrites under f.
tff(a_t,type, a: $tType ).
tff(b_t,type, b: $tType ).
tff(f,type, f: a > b ).
tff(c,type, c: a ).
tff(d,type, d: a ).
tff(one,axiom, ! [X: a,Y: a] : X = Y ).
tff(goal,conjecture, f(c) = f(d) ).
