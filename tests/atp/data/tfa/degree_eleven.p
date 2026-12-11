%------------------------------------------------------------------------------
% File     : degree_eleven.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : 1000 <= a^11 exactly when 1 < a, over the integers
% Status   : Theorem
% Comments : The shape of ARI662_1. Each case bounds a on both sides (a <= 1
%            with a^11 >= 1000, or a >= 2 with a^11 < 1000), and the
%            arithmetic decision tries every integer between the bounds;
%            a^11 is past the degree of the products of rows (TV_DEG), not
%            past the degree of a monomial (TV_MDEG).
%------------------------------------------------------------------------------
tff(a_type, type, a: $int).
tff(eleven, conjecture, ( $lesseq(1000, $product($product($product($product($product($product($product($product($product($product(a,a),a),a),a),a),a),a),a),a),a)) <=> $less(1, a) )).
%------------------------------------------------------------------------------
