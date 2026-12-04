%------------------------------------------------------------------------------
% File     : remainder.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : The remainder by 2 of 2a+b for b in {0, 1}
% Status   : Theorem
% Comments : The pattern rem(X) binds X; R comes from matching the clause's
%            literal rem(X) = R against the negated conjecture, and Q, which
%            nothing binds, from the smallest int terms of the conjecture.
%------------------------------------------------------------------------------
tff(rem_decl, type, rem: $int > $int).
tff(rem_unique, axiom,
    ! [X: $int, Q: $int, R: $int] :
      ( ( X = $sum($product(2, Q), R) & $lesseq(0, R) & $less(R, 2) )
     => rem(X) = R ) ).
tff(rem_of_sum, conjecture,
    ! [A: $int, B: $int] :
      ( ( $lesseq(0, B) & $less(B, 2) ) => rem($sum($product(2, A), B)) = B ) ).
%------------------------------------------------------------------------------
