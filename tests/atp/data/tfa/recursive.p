%------------------------------------------------------------------------------
% File     : recursive.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A function defined by recursion on its first argument
% English  : u(N, Y) applies f(X) = 2X + 1 to Y N times, so u(2, c) is
%            4c + 3.
% Status   : Theorem
% Comments : The search unfolds u(2, c) through the recursive case twice
%            and the base case once. That needs an ordering under which
%            u(N, Y) can rewrite toward its arithmetic unfolding (LPO with
%            the arithmetic symbols lowest, src/fol/arith.c) and the
%            comparisons N > 0 below the equations they guard, so a
%            clause's equation stays maximal for superposition.
%------------------------------------------------------------------------------
tff(u_decl, type, u: ( $int * $int ) > $int).
tff(f_decl, type, f: $int > $int).
tff(c_decl, type, c: $int).
tff(f_def, axiom, ! [X: $int] : f(X) = $sum($product(2, X), 1)).
tff(u_def, axiom,
    ! [N: $int, Y: $int] :
      ( ( $lesseq(N, 0) => u(N, Y) = Y )
      & ( ~ $lesseq(N, 0) => u(N, Y) = f(u($difference(N, 1), Y)) ) ) ).
tff(goal, conjecture, u(2, c) = $sum($product(4, c), 3)).
%------------------------------------------------------------------------------
