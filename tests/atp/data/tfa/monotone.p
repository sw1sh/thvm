%------------------------------------------------------------------------------
% File     : monotone.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A strictly increasing function at a and a+1
% Status   : Theorem
% Comments : No subterm holds both variables of the monotonicity axiom; its
%            instance binds X by f(X) and completes Y by f(Y).
%------------------------------------------------------------------------------
tff(f_decl, type, f: $int > $int).
tff(a_decl, type, a: $int).
tff(f_increasing, axiom,
    ! [X: $int, Y: $int] : ( $less(X, Y) => $less(f(X), f(Y)) ) ).
tff(f_step, conjecture, $less(f(a), f($sum(a, 1)))).
%------------------------------------------------------------------------------
