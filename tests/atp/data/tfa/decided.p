% A conjecture arithmetic decides with an instance of an axiom: its proof
% cites the axiom.
tff(p_decl, type, p: $int > $int).
tff(range_p, axiom, ! [X: $int] : $lesseq(0, p(X))).
tff(square_mean, conjecture, ! [X: $int] : $less($product(2, p(X)), $sum($product(3, p(X)), 1))).
