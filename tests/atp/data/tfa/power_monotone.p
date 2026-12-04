%------------------------------------------------------------------------------
% File     : power_monotone.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Powers of 2 grow with the exponent
% Status   : Theorem
% Comments : With b = a + d (the witness Skolemized), pw(2, b) = pw(2, a) pw(2, d)
%            by matching pw(X, Y + Z) modulo arithmetic; the product of
%            pw(2, a) >= 0 and pw(2, d) - 1 >= 0 closes the case.
%------------------------------------------------------------------------------
tff(pw_decl, type, pw: ($int * $int) > $int).
tff(pw_nonnegative, axiom, ! [X: $int, Y: $int] : $lesseq(0, pw(X, Y))).
tff(pw_add, axiom,
    ! [X: $int, Y: $int, Z: $int] :
      ( ( $lesseq(0, X) & $lesseq(0, Y) & $lesseq(0, Z) )
     => pw(X, $sum(Y, Z)) = $product(pw(X, Y), pw(X, Z)) ) ).
tff(le_witness, axiom,
    ! [X: $int, Y: $int] :
      ( ( $lesseq(0, X) & $lesseq(X, Y) ) => ? [Z: $int] : ( $lesseq(0, Z) & Y = $sum(X, Z) ) ) ).
tff(pw2_positive, axiom, ! [X: $int] : ( $lesseq(0, X) => $lesseq(1, pw(2, X)) ) ).
tff(pw2_monotone, conjecture,
    ! [X: $int, Y: $int] :
      ( ( $lesseq(0, X) & $lesseq(X, Y) ) => $lesseq(pw(2, X), pw(2, Y)) ) ).
%------------------------------------------------------------------------------
