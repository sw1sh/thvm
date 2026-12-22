% Status : Theorem
% Quoted names, with a case on the variable equation.
tff(a_t,type, 'A sort': $tType ).
tff(f,type, 'F f': 'A sort' > $int ).
tff(c,type, 'C c': 'A sort' ).
tff(two,axiom, ! [X: 'A sort'] : ( X = 'C c' | 'F f'(X) = 7 ) ).
tff(ax,axiom, 'F f'('C c') = 7 ).
tff(goal,conjecture, ! [X: 'A sort'] : $greater('F f'(X),6) ).
