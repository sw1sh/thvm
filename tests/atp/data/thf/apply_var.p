%------------------------------------------------------------------------------
% File     : apply_var.p
% Domain   : Higher-order (TH0)
% Problem  : A function variable applied twice
% Status   : Theorem
% Comments : twice takes a function argument, and f is used both applied
%            and as a value, so f @ a goes through the application symbol.
%------------------------------------------------------------------------------
thf(a_type, type, a: $i).
thf(f_type, type, f: $i > $i).
thf(twice_type, type, twice: ($i > $i) > $i > $i).
thf(twice_def, axiom, ! [F: $i > $i, X: $i] : ((twice @ F @ X) = (F @ (F @ X)))).
thf(f_a, axiom, (f @ a) = a).
thf(goal, conjecture, (twice @ f @ a) = a).
%------------------------------------------------------------------------------
