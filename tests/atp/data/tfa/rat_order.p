%------------------------------------------------------------------------------
% File     : rat_order.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Below one half is below one
% Status   : Theorem
% Comments : Transitivity of $less and the numeral fact 1/2 < 1.
%------------------------------------------------------------------------------
tff(below_half, conjecture,
    ! [X: $rat] : ( $less(X,1/2) => $lesseq(X,1/1) ) ).
%------------------------------------------------------------------------------
