% Status : CounterSatisfiable
% At most two elements in sort a say nothing about sort b.
tff(a_t,type, a: $tType ).
tff(b_t,type, b: $tType ).
tff(f,type, f: a > b ).
tff(q,type, q: b > $o ).
tff(two,axiom, ! [X: a,Y: a,Z: a] : ( X = Y | Y = Z | X = Z ) ).
tff(q1,axiom, ? [X: b] : q(X) ).
tff(goal,conjecture, ! [X: b] : q(X) ).
