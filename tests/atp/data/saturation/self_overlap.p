%------------------------------------------------------------------------------
% File     : self_overlap.p
% Domain   : Saturation
% Problem  : A refutation that needs an equation superposed into itself
% English  : f(f(X)) = g(X) overlaps itself at f(f(f(X))), giving
%            f(g(X)) = g(f(X)); neither side of the goal reduces, so a
%            clausal saturation that skips the self-overlap saturates and
%            would claim a model.  The or-clause sends the problem to the
%            clausal pre-pass.
% Status   : Unsatisfiable
%------------------------------------------------------------------------------
cnf(ff_g, axiom, f(f(X)) = g(X)).
cnf(p_or_q, axiom, p(b) | q(b)).
cnf(goal, negated_conjecture, f(g(a)) != g(f(a))).
%------------------------------------------------------------------------------
