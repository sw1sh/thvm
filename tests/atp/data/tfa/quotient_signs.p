%------------------------------------------------------------------------------
% File     : quotient_signs.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : a + (b - a)/(1 + m) < x when a < b, a < x, m >= (b - a)/(x - a)
% Status   : Theorem
% Comments : ARI641_1 without its $ceiling. Defining q = 1/(x - a) and
%            r = 1/(1 + m) needs 1 + m nonzero, and the refutation needs
%            q > 0, then m > 0, then r > 0: signs that the products of pairs
%            force one after the other (tv_split_atoms), not all at once.
%------------------------------------------------------------------------------
tff(m_type, type, m: $real).
tff(x_type, type, x: $real).
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(a_below_b, hypothesis, $less(a, b)).
tff(x_above_a, hypothesis, $greater(x, a)).
tff(m_large, hypothesis, $greatereq(m, $product($quotient(1.0, $sum($product(-1.0, a), x)), $sum($product(-1.0, a), b)))).
tff(below_x, conjecture, $less($sum(a, $product($quotient(1.0, $sum(1.0, m)), $sum($product(-1.0, a), b))), x)).
%------------------------------------------------------------------------------
