%------------------------------------------------------------------------------
% File     : degree_three_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : abc + 2 > a + b + c for reals a, b above 1 and c above 0
% Status   : CounterSatisfiable
% Comments : False at a = b = 3/2, c = 1/10: degree_three.p's search must
%            not refute it.
%------------------------------------------------------------------------------
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(c_type, type, c: $real).
tff(a_above, hypothesis, $greater(a, 1.0)).
tff(b_above, hypothesis, $greater(b, 1.0)).
tff(c_positive, hypothesis, $greater(c, 0.0)).
tff(product_wins, conjecture, $greater($sum($product($product(a, b), c), 2.0), $sum($sum(a, b), c))).
%------------------------------------------------------------------------------
