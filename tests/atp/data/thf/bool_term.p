%------------------------------------------------------------------------------
% File     : bool_term.p
% Domain   : Higher-order (TH0)
% Problem  : Equivalent formulas are equal arguments
% Status   : Theorem
% Comments : Booleans in term position and Boolean extensionality: h maps
%            equivalent propositions, and equivalent $o variables, alike.
%------------------------------------------------------------------------------
thf(p_type, type, p: $o).
thf(q_type, type, q: $o).
thf(h_type, type, h: $o > $i).
thf(goal, conjecture,
    ((h @ (p & q)) = (h @ (q & p)))
  & ! [F: $o > $i, A: $o, B: $o] : ((A <=> B) => ((F @ A) = (F @ B)))).
%------------------------------------------------------------------------------
