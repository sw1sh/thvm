%------------------------------------------------------------------------------
% File     : univ_conj.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A bound on f everywhere bounds it at a
% Status   : Theorem
% Comments : The negated conjecture holds a universal; its instance at a,
%            a term of the conjecture, refutes it (tv_univ).
%------------------------------------------------------------------------------
tff(f_type, type, f: $int > $int).
tff(a_type, type, a: $int).

tff(bound, conjecture,
    ( ! [X: $int] : $lesseq(f(X), $sum(X, 2))
   => $lesseq(f(a), $sum(a, 3)) )).
%------------------------------------------------------------------------------
