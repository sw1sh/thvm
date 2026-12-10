%------------------------------------------------------------------------------
% File     : degree_eleven_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : 3000 <= a^11 exactly when 1 < a, over the integers
% Status   : CounterSatisfiable
% Comments : False at a = 2, where a^11 = 2048: degree_eleven.p's case
%            enumeration must not refute it.
%------------------------------------------------------------------------------
tff(a_type, type, a: $int).
tff(eleven, conjecture, ( $lesseq(3000, $product($product($product($product($product($product($product($product($product($product(a,a),a),a),a),a),a),a),a),a),a)) <=> $less(1, a) )).
%------------------------------------------------------------------------------
