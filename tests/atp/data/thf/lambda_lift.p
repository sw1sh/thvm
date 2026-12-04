%------------------------------------------------------------------------------
% File     : lambda_lift.p
% Domain   : Higher-order (TH0)
% Problem  : A lambda term passed to a higher-order function
% Status   : Theorem
% Comments : The lambda term is lifted to a fresh constant with a defining
%            axiom; the conjecture also needs a beta redex reduced.
%------------------------------------------------------------------------------
thf(c_type, type, c: $i).
thf(g_type, type, g: $i > $i > $i).
thf(at_c_type, type, at_c: ($i > $i) > $i).
thf(at_c_def, axiom, ! [F: $i > $i] : ((at_c @ F) = (F @ c))).
thf(goal, conjecture,
    (at_c @ (^ [X: $i] : (g @ X @ X))) = ((^ [Y: $i] : (g @ Y @ c)) @ c)).
%------------------------------------------------------------------------------
