% Satisfiable, smallest model of size 6: six distinct constants, and no
% element has more than six r-successors. The second axiom has 36 million
% ground literals at size 6, but an equation satisfies each instance.
fof(distinct, axiom,
    ( c1 != c2 & c1 != c3 & c1 != c4 & c1 != c5 & c1 != c6
    & c2 != c3 & c2 != c4 & c2 != c5 & c2 != c6 & c3 != c4
    & c3 != c5 & c3 != c6 & c4 != c5 & c4 != c6 & c5 != c6 )).
fof(at_most_six, axiom,
    ! [X, Y0, Y1, Y2, Y3, Y4, Y5, Y6] :
      ( ( r(X, Y0) & r(X, Y1) & r(X, Y2) & r(X, Y3) & r(X, Y4) & r(X, Y5) & r(X, Y6) )
     => ( Y0 = Y1 | Y0 = Y2 | Y0 = Y3 | Y0 = Y4 | Y0 = Y5 | Y0 = Y6 | Y1 = Y2
        | Y1 = Y3 | Y1 = Y4 | Y1 = Y5 | Y1 = Y6 | Y2 = Y3 | Y2 = Y4 | Y2 = Y5
        | Y2 = Y6 | Y3 = Y4 | Y3 = Y5 | Y3 = Y6 | Y4 = Y5 | Y4 = Y6 | Y5 = Y6 ) )).
fof(some, axiom, ! [X] : ? [Y] : ( r(X, Y) & X != Y )).
