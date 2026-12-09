%------------------------------------------------------------------------------
% File     : partial_app.p
% Domain   : Higher-order (TH0)
% Problem  : A predicate between p and q exists (after SYO266^5)
% Status   : Theorem
% Comments : The witness S := q is a constant always applied in the problem,
%            so the plain encoding makes it a first-order predicate, no value
%            of S's sort, and gives up; the partial applications
%            (THVM_ATP_THF_PARTIAL) give q a value q_pa0.
%------------------------------------------------------------------------------
thf(p_type, type, p: $i > $o).
thf(q_type, type, q: $i > $o).
thf(goal, conjecture,
    (! [X: $i] : ((p @ X) | (q @ X)))
 => (? [S: $i > $o] : ! [X: $i] : (((S @ X) | (p @ X)) & (~ (S @ X) | (q @ X))))).
%------------------------------------------------------------------------------
