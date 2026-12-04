% The negated conjecture names a Skolem constant sk; resolving s(sk) with
% the first axiom derives the ground p(sk) | q(sk), which splits into two
% components whose avatar_definition bodies mention sk.  With first-negative
% selection every refutation goes through those components
% (tests/atp/test_atp_avatar.c).
fof(split, axiom, ![X]: (s(X) => (p(X) | q(X)))).
fof(pr, axiom, ![X]: (p(X) => r(X))).
fof(qr, axiom, ![X]: (q(X) => r(X))).
fof(goal, conjecture, ![X]: (s(X) => r(X))).
