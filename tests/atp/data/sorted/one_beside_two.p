% Status : Satisfiable
% Sort a has one element, sort b two.
tff(a_t,type, a: $tType ).
tff(b_t,type, b: $tType ).
tff(c1,type, c1: b ).
tff(c2,type, c2: b ).
tff(one,axiom, ! [X: a,Y: a] : X = Y ).
tff(two,axiom, c1 != c2 ).
