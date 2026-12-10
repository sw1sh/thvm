%------------------------------------------------------------------------------
% File     : witness_between.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : An integer and a rational between 1/3 and 17/50 times it over 3
% Status   : Theorem
% Comments : No numeral of the witness pool lies in (1/3, 17/50): with X = 3
%            from the pool, Y = 101/300 is the midpoint of the roots of
%            9Y - 3 and 50Y - 17 (ta_cm_solve_last), as in ARI733_1.
%------------------------------------------------------------------------------
tff(between, conjecture,
    ? [X: $int, Y: $rat] :
      ( $greater(X, 2)
      & $less(X, 4)
      & $greater($product(9/1, Y), $to_rat(X))
      & $less($product(50/1, Y), 17/1) ) ).
%------------------------------------------------------------------------------
