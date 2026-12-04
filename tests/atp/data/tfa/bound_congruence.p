%------------------------------------------------------------------------------
% File     : bound_congruence.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : An integer at least 0 and below 1 is 0, under a function too
% Status   : Theorem
% Comments : The decision refutes with the equation X = 0 the integer
%            bounds 0 <= X < 1 give, substituted into p(f(X)); the lemma's
%            certificate derives it by antisymmetry from X >= 0 and the cut
%            of X < 1, prints it as an equation and rewrites with it
%            (congruence).
%------------------------------------------------------------------------------
tff(f_decl, type, f: $int > $int).
tff(p_decl, type, p: $int > $o).
tff(p_f_unit, conjecture,
    ! [X: $int] : ( ( $lesseq(0, X) & $less(X, 1) & p(f(0)) ) => p(f(X)) ) ).
%------------------------------------------------------------------------------
