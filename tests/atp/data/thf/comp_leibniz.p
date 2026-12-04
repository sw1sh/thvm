%------------------------------------------------------------------------------
% File     : comp_leibniz.p
% Domain   : Higher-order (TH0)
% Problem  : Leibniz equality is symmetric
% Status   : Theorem
% Comments : The proof instantiates P with ^ [Z] : ~ (Q @ Z), no term of
%            the problem: the comprehension constants supply it as not(Q).
%------------------------------------------------------------------------------
thf(leq_type, type, leq: $i > $i > $o).
thf(leq_def, definition,
    leq = (^ [X: $i, Y: $i] : ! [P: $i > $o] : ((P @ X) => (P @ Y)))).
thf(goal, conjecture, ! [X: $i, Y: $i] : ((leq @ X @ Y) => (leq @ Y @ X))).
%------------------------------------------------------------------------------
