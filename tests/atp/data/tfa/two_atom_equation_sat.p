%------------------------------------------------------------------------------
% File     : two_atom_equation_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : 5a + 11b = 1 leaves no product ab strictly between -37 and -2
% Status   : CounterSatisfiable
% Comments : False: a = 9, b = -4 gives ab = -36. The parameter of
%            two_atom_equation.p must not refute it.
%------------------------------------------------------------------------------
tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(equation, axiom, $sum($product(5, a), $product(11, b)) = 1).
tff(between, conjecture, ( $lesseq(-2, $product(a, b)) | $greatereq(-37, $product(a, b)) )).
%------------------------------------------------------------------------------
