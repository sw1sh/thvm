%------------------------------------------------------------------------------
% File     : witness_between_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : witness_between.p with 16/50 for 17/50: no rational between
% Status   : CounterSatisfiable
% Comments : X is 3, and 1/3 < Y < 8/25 has no solution: the roots' values
%            must not make a witness.
%------------------------------------------------------------------------------
tff(between, conjecture,
    ? [X: $int, Y: $rat] :
      ( $greater(X, 2)
      & $less(X, 4)
      & $greater($product(9/1, Y), $to_rat(X))
      & $less($product(50/1, Y), 16/1) ) ).
%------------------------------------------------------------------------------
