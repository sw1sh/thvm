%------------------------------------------------------------------------------
% File     : solved_congruence.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : X + b = 3 puts X in place of 3 - b under a function
% Status   : Theorem
% Comments : The wide decision solves the equation for one of its atoms
%            and substitutes the value; the lemma's certificate prints the
%            solved equation (equation) and rewrites with it (congruence).
%------------------------------------------------------------------------------
tff(b_decl, type, b: $int).
tff(f_decl, type, f: $int > $int).
tff(p_decl, type, p: $int > $o).
tff(p_f_value, axiom, p(f($difference(3, b)))).
tff(p_f_sum, conjecture,
    ! [X: $int] : ( $sum(X, b) = 3 => p(f(X)) ) ).
%------------------------------------------------------------------------------
