%------------------------------------------------------------------------------
% File     : partial_false.p
% Domain   : Higher-order (TH0)
% Problem  : No predicate is both p and false at every point (false)
% Status   : CounterSatisfiable
% Comments : The partial applications (THVM_ATP_THF_PARTIAL) give p and the
%            sections of r values of S's sort; none of them is a witness.
%------------------------------------------------------------------------------
thf(p_type, type, p: $i > $o).
thf(r_type, type, r: $i > $i > $o).
thf(goal, conjecture,
    ? [S: $i > $o] : ! [X: $i] : ((S @ X) & ~ (p @ X) & ~ (r @ X @ X))).
%------------------------------------------------------------------------------
