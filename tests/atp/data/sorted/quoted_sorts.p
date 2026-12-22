% Status : CounterSatisfiable
% Quoted names find their sorts through the reader's stand-ins.
tff(a_t,type, 'A sort': $tType ).
tff(b_t,type, b: $tType ).
tff(f,type, 'F f': 'A sort' > b ).
tff(k,type, 'K k': b ).
tff(one,axiom, ! [X: 'A sort',Y: 'A sort'] : X = Y ).
tff(ex,axiom, ? [X: b] : ( X != 'K k' ) ).
tff(goal,conjecture, ! [X: 'A sort'] : 'F f'(X) = 'K k' ).
