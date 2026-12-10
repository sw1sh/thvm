%------------------------------------------------------------------------------
% File     : two_atom_equation.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : 5a + 11b = 1 leaves no product ab strictly between -36 and -2
% Status   : Theorem
% Comments : The shape of ARI664_1. The integer solutions are a = 9 - 11t,
%            b = -4 + 5t, so ab = -55t^2 + 89t - 36: -36 at t = 0, -2 at
%            t = 1, below -36 at every other integer. The arithmetic
%            decision solves the equation over a parameter (tv_param in
%            tools/atp_cli/tff_valid.c) and refutes the polynomial in it.
%------------------------------------------------------------------------------
tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(equation, axiom, $sum($product(5, a), $product(11, b)) = 1).
tff(between, conjecture, ( $lesseq(-2, $product(a, b)) | $greatereq(-36, $product(a, b)) )).
%------------------------------------------------------------------------------
