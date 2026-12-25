% Status : CounterSatisfiable
% The one element of sort a says nothing about the constants of sort b.
tff(a_t,type, a: $tType ).
tff(b_t,type, b: $tType ).
tff(k,type, k: a ).
tff(c,type, c: b ).
tff(d,type, d: b ).
tff(q,type, q: b > $o ).
tff(one,axiom, ! [X: a] : X = k ).
tff(qc,axiom, q(c) ).
tff(goal,conjecture, q(d) ).
