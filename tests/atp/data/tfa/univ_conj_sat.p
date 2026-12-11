%------------------------------------------------------------------------------
% File     : univ_conj_sat.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A bound on f everywhere does not bound it lower at a
% Status   : CounterSatisfiable
% Comments : f(X) = X + 2 satisfies the hypothesis and not the conclusion.
%------------------------------------------------------------------------------
tff(f_type, type, f: $int > $int).
tff(a_type, type, a: $int).

tff(bound, conjecture,
    ( ! [X: $int] : $lesseq(f(X), $sum(X, 2))
   => $lesseq(f(a), $sum(a, 1)) )).
%------------------------------------------------------------------------------
