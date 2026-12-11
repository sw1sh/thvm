%------------------------------------------------------------------------------
% File     : degree_four_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : (a + b + c)^4 >= 30 abc(a + b + c) for positive reals a, b, c
% Status   : CounterSatisfiable
% Comments : False at a = b = c = 1 (81 < 90): degree_four.p's products must
%            not refute it.
%------------------------------------------------------------------------------
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(c_type, type, c: $real).
tff(a_positive, hypothesis, $greater(a, 0.0)).
tff(b_positive, hypothesis, $greater(b, 0.0)).
tff(c_positive, hypothesis, $greater(c, 0.0)).
tff(power_wins, conjecture, $greatereq($product($product($sum($sum(a, b), c), $sum($sum(a, b), c)), $product($sum($sum(a, b), c), $sum($sum(a, b), c))), $product(30.0, $product($product($product(a, b), c), $sum($sum(a, b), c))))).
%------------------------------------------------------------------------------
