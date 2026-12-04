%------------------------------------------------------------------------------
% File     : choice.p
% Domain   : Higher-order (TH0)
% Problem  : Hilbert's choice operator
% Status   : Theorem
% Comments : Choice (@+) is outside the encoding: FindProof gives up.
%------------------------------------------------------------------------------
thf(p_type, type, p: $i > $o).
thf(a_type, type, a: $i).
thf(p_a, axiom, p @ a).
thf(goal, conjecture, p @ (@+ [X: $i] : (p @ X))).
%------------------------------------------------------------------------------
