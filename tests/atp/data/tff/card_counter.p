%------------------------------------------------------------------------------
% File     : card_counter.p
% Domain   : Typed first-order (TF0)
% Problem  : A one-element sort does not collapse a two-element sort
% English  : Sort a has exactly one element, sort b has two distinct
%            constants; b1 = b2 does not follow.
% Status   : CounterSatisfiable
% Comments : Plain sort erasure makes the axioms contradictory (every
%            element equals every other) and proves the conjecture.  The
%            monotonicity erasure tags a, so no prover may say Theorem.
%------------------------------------------------------------------------------
tff(a_type, type, a: $tType).
tff(b_type, type, b: $tType).
tff(b1_decl, type, b1: b).
tff(b2_decl, type, b2: b).
tff(a_one, axiom, ![X: a, Y: a]: X = Y).
tff(b_two, axiom, b1 != b2).
tff(collapse, conjecture, b1 = b2).
%------------------------------------------------------------------------------
