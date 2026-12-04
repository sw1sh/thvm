%------------------------------------------------------------------------------
% File     : comp_k.p
% Domain   : Higher-order (TH0)
% Problem  : A projection exists
% Status   : Theorem
% Comments : The witness ^ [X, Y] : X is no term of the problem: the plain
%            encoding gives up, and the comprehension constants
%            (THVM_ATP_THF_COMPREHENSION) supply the curried K.
%------------------------------------------------------------------------------
thf(goal, conjecture, ? [F: $i > $i > $i] : ! [X: $i, Y: $i] : ((F @ X @ Y) = X)).
%------------------------------------------------------------------------------
