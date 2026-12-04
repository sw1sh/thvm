%------------------------------------------------------------------------------
% File     : shifted.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : An axiom about f(X+1) read at f(Y)
% Status   : Theorem
% Comments : No subterm of the conjecture is an instance of g(f(X+1)), so
%            only matching modulo arithmetic (X := Y-1) finds the instance
%            the arithmetic decision needs.
%------------------------------------------------------------------------------
tff(f_decl, type, f: $int > $int).
tff(g_decl, type, g: $int > $int).
tff(g_f_shift, axiom,
    ! [X: $int] : ( $lesseq(0, X) => g(f($sum(X, 1))) = X ) ).
tff(g_f_nonnegative, conjecture,
    ! [Y: $int] : ( $lesseq(1, Y) => $lesseq(0, g(f(Y))) ) ).
%------------------------------------------------------------------------------
