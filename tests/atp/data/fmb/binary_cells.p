% Status   : Satisfiable
% Four distinct elements. Both off-diagonal entries are needed.
fof(different,axiom,a != b).
fof(diagonal,axiom,![X]:f(X,X) = X).
fof(left,axiom,(f(a,b) != a & f(a,b) != b)).
fof(right,axiom,(f(b,a) != a & f(b,a) != b)).
fof(distinct,axiom,f(a,b) != f(b,a)).
