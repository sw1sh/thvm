%------------------------------------------------------------------------------
% File     : quotient_signs_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : quotient_signs.p with the conclusion reversed
% Status   : CounterSatisfiable
% Comments : False at a = 0, b = 1, x = 1, m = 1: quotient_signs.p's forced
%            signs must not refute it.
%------------------------------------------------------------------------------
tff(m_type, type, m: $real).
tff(x_type, type, x: $real).
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(a_below_b, hypothesis, $less(a, b)).
tff(x_above_a, hypothesis, $greater(x, a)).
tff(m_large, hypothesis, $greatereq(m, $product($quotient(1.0, $sum($product(-1.0, a), x)), $sum($product(-1.0, a), b)))).
tff(above_x, conjecture, $greater($sum(a, $product($quotient(1.0, $sum(1.0, m)), $sum($product(-1.0, a), b))), x)).
%------------------------------------------------------------------------------
