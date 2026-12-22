% Status : Theorem
% A sort with one element under an integer function.
tff(a_t,type, a: $tType ).
tff(f,type, f: a > $int ).
tff(c,type, c: a ).
tff(one,axiom, ! [X: a] : X = c ).
tff(ax,axiom, f(c) = 4 ).
tff(goal,conjecture, ! [X: a] : $less(f(X),5) ).
