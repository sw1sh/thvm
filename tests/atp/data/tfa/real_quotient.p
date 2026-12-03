%------------------------------------------------------------------------------
% File     : real_quotient.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Dividing and multiplying back
% Status   : Theorem
% Comments : The quotient axiom: Y != 0 => (X / Y) * Y = X.
%------------------------------------------------------------------------------
tff(divide_back, conjecture,
    ! [X: $real] : ( X != 0.0 => $product($quotient(2.0,X),X) = 2.0 ) ).
%------------------------------------------------------------------------------
