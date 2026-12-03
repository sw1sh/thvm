%------------------------------------------------------------------------------
% File     : rebound_nested.p
% Domain   : Saturation
% Problem  : A binder shadowing an enclosing binder of the same name
% Status   : Theorem
% Comment  : Merging the two X gives the Horn clause ~p(X) | q(X), whose
%            saturation with p(a), ~q(b) is a model.
%------------------------------------------------------------------------------
fof(p_q, axiom, ![X]: (p(X) => ![X]: q(X))).
fof(p_a, axiom, p(a)).
fof(goal, conjecture, q(b)).
%------------------------------------------------------------------------------
