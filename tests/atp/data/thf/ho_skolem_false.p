%------------------------------------------------------------------------------
% File     : ho_skolem_false.p
% Domain   : Higher-order (TH0)
% Problem  : A total relation need not be total backwards (false)
% Status   : CounterSatisfiable
% Comments : As ho_skolem.p with the arguments of r swapped in the
%            conclusion: the Skolem function of the antecedent, which the
%            higher-order Skolemization makes a term, must not prove it.
%------------------------------------------------------------------------------
thf(r_type, type, r: $i > $i > $o).
thf(goal, conjecture,
    (! [X: $i] : ? [Y: $i] : (r @ X @ Y))
 => (? [F: $i > $i] : ! [X: $i] : (r @ (F @ X) @ X))).
%------------------------------------------------------------------------------
