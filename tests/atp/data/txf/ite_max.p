%------------------------------------------------------------------------------
% File     : ite_max.p
% Domain   : Typed first-order with FOOL and arithmetic (TX0)
% Problem  : The maximum of two integers is at least each
% Status   : Theorem
% Comments : The shape of SYN000_4's max_defn: $ite in term and in formula
%            position, under arithmetic.
%------------------------------------------------------------------------------
tff(max_type, type, max: ($int * $int) > $int).
tff(max_defn, axiom, ! [X: $int, Y: $int] : max(X, Y) = $ite($greatereq(X, Y), X, Y)).
tff(max_bound, conjecture,
    ! [X: $int, Y: $int] :
      $ite($greatereq(X, Y), $greatereq(max(X, Y), Y), $greatereq(max(X, Y), X))).
%------------------------------------------------------------------------------
