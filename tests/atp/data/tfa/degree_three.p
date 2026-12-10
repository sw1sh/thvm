%------------------------------------------------------------------------------
% File     : degree_three.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : abc + 2 > a + b + c for reals a, b, c above 1
% Status   : Theorem
% Comments : With x = a - 1, y = b - 1 and z = c - 1, the difference is
%            xy + yz + xz + xyz: a certificate of degree 3, past the
%            products of pairs, that the simplex of the arithmetic decision
%            finds (tv_prod3) and Fourier-Motzkin elimination checks.
%------------------------------------------------------------------------------
tff(a_type, type, a: $real).
tff(b_type, type, b: $real).
tff(c_type, type, c: $real).
tff(a_above, hypothesis, $greater(a, 1.0)).
tff(b_above, hypothesis, $greater(b, 1.0)).
tff(c_above, hypothesis, $greater(c, 1.0)).
tff(product_wins, conjecture, $greater($sum($product($product(a, b), c), 2.0), $sum($sum(a, b), c))).
%------------------------------------------------------------------------------
