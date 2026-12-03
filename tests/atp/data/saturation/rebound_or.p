%------------------------------------------------------------------------------
% File     : rebound_or.p
% Domain   : Saturation
% Problem  : Sibling binders of one variable name under a disjunction
% Status   : Theorem
% Comment  : Merging the two X into one variable gives p(X) | q(X), a
%            weaker clause whose saturation with ~p(a), ~q(b) is a model.
%------------------------------------------------------------------------------
fof(p_or_q, axiom, (![X]: p(X)) | (![X]: q(X))).
fof(goal, conjecture, p(a) | q(b)).
%------------------------------------------------------------------------------
