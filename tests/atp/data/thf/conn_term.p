%------------------------------------------------------------------------------
% File     : conn_term.p
% Domain   : Higher-order (TH0)
% Problem  : Connectives and quantifiers used as terms
% Status   : Theorem
% Comments : (~) as an argument, (&) applied to its arguments, and !!
%            applied to a predicate; each is expanded to the lambda term it
%            denotes.
%------------------------------------------------------------------------------
thf(p_type, type, p: $i > $o).
thf(q_type, type, q: $o).
thf(k_type, type, k: ($o > $o) > $o).
thf(k_not, axiom, k @ (~)).
thf(all_p, axiom, !! @ p).
thf(goal, conjecture,
    (k @ (^ [X: $o] : ~ X)) & (((&) @ q @ q) <=> q) & ! [Y: $i] : (p @ Y)).
%------------------------------------------------------------------------------
