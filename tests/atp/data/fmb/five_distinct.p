% Satisfiable, smallest model of size 5: five distinct constants under a
% transitive relation.  No positive equation, so the input is monotone.
fof(distinct, axiom,
    ( c1 != c2 & c1 != c3 & c1 != c4 & c1 != c5 & c2 != c3
    & c2 != c4 & c2 != c5 & c3 != c4 & c3 != c5 & c4 != c5 )).
fof(trans, axiom, ! [X, Y, Z] : ((r(X, Y) & r(Y, Z)) => r(X, Z))).
fof(chain, axiom, ( r(c1, c2) & r(c2, c3) & r(c3, c4) & r(c4, c5) & ~ r(c5, c1) )).
