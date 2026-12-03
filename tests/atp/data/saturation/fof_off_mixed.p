%------------------------------------------------------------------------------
% File     : fof_off_mixed.p
% Domain   : Saturation
% Problem  : Unit equalities in cnf and fof records
% Status   : Unsatisfiable
% Comment  : With the FOF front end off (--fof=0) the unit-equality reader
%            skips the fof record, and the cnf records alone saturate.
%------------------------------------------------------------------------------
cnf(f_a, axiom, f(a) = b).
fof(b_c, axiom, b = c).
cnf(goal, negated_conjecture, f(a) != c).
%------------------------------------------------------------------------------
