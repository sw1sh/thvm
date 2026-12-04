%------------------------------------------------------------------------------
% File     : decreasing.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A strictly increasing function decreasing from a to a+1
% Status   : CounterSatisfiable
% Comments : False where f is the identity.  The wide arithmetic decision
%            instantiates the axiom at a and a+1 and must not refute it;
%            FindProof must claim neither Theorem nor a model.
%------------------------------------------------------------------------------
tff(f_decl, type, f: $int > $int).
tff(a_decl, type, a: $int).
tff(f_increasing, axiom,
    ! [X: $int, Y: $int] : ( $less(X, Y) => $less(f(X), f(Y)) ) ).
tff(f_down, conjecture, $less(f($sum(a, 1)), f(a))).
%------------------------------------------------------------------------------
