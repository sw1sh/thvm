%------------------------------------------------------------------------------
% File     : ground.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Ground arithmetic over the three numeric sorts
% English  : 3 * 4 < 10 + 3, 5.55 + -3.05 = 2.5, -13/4 < -3, and the
%            Euclidean, truncating and flooring divisions of 7 and -7 by -2.
% Status   : Theorem
% Comments : Decided by evaluation alone.
%------------------------------------------------------------------------------
tff(ground, conjecture,
    ( $less($product(3,4),$sum(10,3))
    & $sum(5.55,-3.05) = 2.5
    & $less(-13/4,-3/1)
    & $quotient_e(7,-2) = -3
    & $remainder_e(-7,-2) = 1
    & $quotient_t(-7,2) = -3
    & $quotient_f(-7,2) = -4
    & $remainder_f(-7,2) = 1
    & $to_int(-2.5) = -3
    & $is_int($to_real(4))
    & ~ $is_int(1/2) ) ).
%------------------------------------------------------------------------------
