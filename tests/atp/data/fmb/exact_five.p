% Satisfiable, by models of exactly five elements: five distinct constants
% cover the domain (a positive equation with a naked variable, so the
% input is not monotone and no larger size has a model).
fof(cover, axiom, ! [X] : (X = c1 | X = c2 | X = c3 | X = c4 | X = c5)).
fof(distinct, axiom,
    ( c1 != c2 & c1 != c3 & c1 != c4 & c1 != c5 & c2 != c3
    & c2 != c4 & c2 != c5 & c3 != c4 & c3 != c5 & c4 != c5 )).
fof(colour, axiom, ( p(c1) & ~ p(c2) )).
