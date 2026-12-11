%------------------------------------------------------------------------------
% File     : degree_four.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : (a + b + c)^4 >= abc(a + b + c) for positive reals a, b, c
% Status   : Theorem
% Comments : Expanded, the difference has no negative coefficient, so it is
%            a sum of products of four of a > 0, b > 0 and c > 0 (Handelman's
%            representation), which the products of degree 3 miss.
%------------------------------------------------------------------------------
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(c_type, type, c: $real).
tff(a_positive, hypothesis, $greater(a, 0.0)).
tff(b_positive, hypothesis, $greater(b, 0.0)).
tff(c_positive, hypothesis, $greater(c, 0.0)).
tff(power_wins, conjecture, $greatereq($product($product($sum($sum(a, b), c), $sum($sum(a, b), c)), $product($sum($sum(a, b), c), $sum($sum(a, b), c))), $product($product($product(a, b), c), $sum($sum(a, b), c)))).
%------------------------------------------------------------------------------
