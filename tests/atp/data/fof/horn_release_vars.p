% The Horn release derives the non-ground units q(Y,a) and r(Y,a), which
% it names with variables V0, V1, ...; the proof's leaf r(X0,a) is one of
% them and must cite its hyper-resolution chain, not the problem file.
fof(r1, axiom, ![X,Y]: (p(X,Y) => q(Y,X))).
fof(r2, axiom, ![X,Y]: (q(X,Y) => r(X,Y))).
fof(f1, axiom, ![Y]: p(a,Y)).
fof(goal, conjecture, ![Z]: r(Z,a)).
