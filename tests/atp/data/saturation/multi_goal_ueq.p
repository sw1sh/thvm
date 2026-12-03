%------------------------------------------------------------------------------
% File     : multi_goal_ueq.p
% Domain   : Saturation
% Problem  : Two negated equations, one refuted by the axioms
% English  : The engine proves several goals as a conjunction, so its
%            saturation leaves c != d open and says nothing about
%            f(a) != b, which the axiom contradicts.
% Status   : Unsatisfiable
%------------------------------------------------------------------------------
cnf(f_a, axiom, f(a) = b).
cnf(goal_1, negated_conjecture, f(a) != b).
cnf(goal_2, negated_conjecture, c != d).
%------------------------------------------------------------------------------
