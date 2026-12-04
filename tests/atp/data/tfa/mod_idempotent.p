%------------------------------------------------------------------------------
% File     : mod_idempotent.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : The remainder of a remainder by the same divisor is itself
% Status   : Theorem
% Comments : With r = md(a, b) and q = dv(r, b), b q = r - md(r, b) lies
%            strictly between -b and b, so q is 0: the case needs the sign of q
%            split three ways and the product (q - 1)(b - 1) >= 0.
%------------------------------------------------------------------------------
tff(md_decl, type, md: ($int * $int) > $int).
tff(dv_decl, type, dv: ($int * $int) > $int).
tff(division, axiom,
    ! [X: $int, Y: $int] :
      ( ( $lesseq(0, X) & $lesseq(1, Y) ) => X = $sum($product(Y, dv(X, Y)), md(X, Y)) ) ).
tff(md_range, axiom,
    ! [X: $int, Y: $int] :
      ( ( $lesseq(0, X) & $lesseq(1, Y) ) => ( $lesseq(0, md(X, Y)) & $less(md(X, Y), Y) ) ) ).
tff(md_idempotent, conjecture,
    ! [X: $int, Y: $int] :
      ( ( $lesseq(0, X) & $lesseq(1, Y) ) => md(md(X, Y), Y) = md(X, Y) ) ).
%------------------------------------------------------------------------------
