%------------------------------------------------------------------------------
% File     : lift_free_var.p
% Domain   : Higher-order (TH0)
% Problem  : A lambda term's free variable is not a constant (false)
% Status   : CounterSatisfiable
% Comments : p holds of ^ [X] : f @ X @ a only.  Lifting the lambda term
%            without abstracting its free variable Y, or sharing one symbol
%            between the two terms, would prove the conjecture.
%------------------------------------------------------------------------------
thf(a_type, type, a: $i).
thf(f_type, type, f: $i > $i > $i).
thf(p_type, type, p: ($i > $i) > $o).
thf(p_at_a, axiom, p @ (^ [X: $i] : (f @ X @ a))).
thf(goal, conjecture, ! [Y: $i] : (p @ (^ [X: $i] : (f @ X @ Y)))).
%------------------------------------------------------------------------------
