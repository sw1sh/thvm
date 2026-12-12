% Status   : Satisfiable
fof(distinct,axiom,a != b).
fof(choice,axiom,((p(a) & q(a) & r(a)) | (p(b) & q(b) & r(b)))).
fof(exclude,axiom,(~p(a) & ~q(a) & ~r(a))).
