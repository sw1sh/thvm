%------------------------------------------------------------------------------
% File     : witness.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A nonnegative integer through the witness of its definition
% Status   : Theorem
% Comments : The axiom defining the order has an existential: the wide
%            arithmetic decision Skolemizes it, seeds its instance by the
%            literal 0 <= X against the conjecture's, and reads q at the
%            witness through the other axiom.
%------------------------------------------------------------------------------
tff(g_decl, type, g: $int > $int).
tff(q_decl, type, q: $int > $int).
tff(nonnegative_image, axiom,
    ! [X: $int] : ( $lesseq(0, X) <=> ? [Y: $int] : ( $lesseq(0, Y) & X = g(Y) ) ) ).
tff(q_on_image, axiom,
    ! [Y: $int] : ( $lesseq(0, Y) => q(g(Y)) = 1 ) ).
tff(q_nonnegative, conjecture,
    ! [X: $int] : ( $lesseq(0, X) => q(X) = 1 ) ).
%------------------------------------------------------------------------------
