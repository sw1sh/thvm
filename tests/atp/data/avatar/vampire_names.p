% Vampire's AVATAR names under THVM_FOL_VAVATAR (tests/atp/test_atp_avatar.c):
% the negated conjecture splits into three ground negative components,
% named last literal first (~r(c) is ~1, ~q(b) ~2, ~p(a) ~3).  p, q and r
% are derived for all X, so no ground unit is registered: each branch
% closes by an empty clause under its own component, one at a time.
cnf(sp, axiom, (~s(X) | p(X))).
cnf(tq, axiom, (~t(X) | q(X))).
cnf(ur, axiom, (~u(X) | r(X))).
cnf(s, axiom, s(X)).
cnf(t, axiom, t(X)).
cnf(u, axiom, u(X)).
cnf(goal, negated_conjecture, (~p(a) | ~q(b) | ~r(c))).
