%------------------------------------------------------------------------------
% File     : definition.p
% Domain   : Higher-order (TH0)
% Problem  : Subset is transitive, subset defined by a lambda term
% Status   : Theorem
% Comments : The definition is an equation of function type with a lambda
%            term on its right: it is read pointwise.
%------------------------------------------------------------------------------
thf(subset_type, type, subset: ($i > $o) > ($i > $o) > $o).
thf(subset_def, definition,
    subset = (^ [A: $i > $o, B: $i > $o] : ! [X: $i] : ((A @ X) => (B @ X)))).
thf(goal, conjecture,
    ! [A: $i > $o, B: $i > $o, C: $i > $o] :
      (((subset @ A @ B) & (subset @ B @ C)) => (subset @ A @ C))).
%------------------------------------------------------------------------------
