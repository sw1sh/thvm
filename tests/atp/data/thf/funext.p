%------------------------------------------------------------------------------
% File     : funext.p
% Domain   : Higher-order (TH0)
% Problem  : Pointwise equal functions are equal
% Status   : Theorem
% Comments : Needs functional extensionality: p holds of f, so of g.
%------------------------------------------------------------------------------
thf(f_type, type, f: $i > $i).
thf(g_type, type, g: $i > $i).
thf(p_type, type, p: ($i > $i) > $o).
thf(f_is_g, axiom, ! [X: $i] : ((f @ X) = (g @ X))).
thf(p_f, axiom, p @ f).
thf(goal, conjecture, p @ g).
%------------------------------------------------------------------------------
