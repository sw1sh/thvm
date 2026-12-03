%------------------------------------------------------------------------------
% File     : goal_only.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : A product has a value
% Status   : Theorem
% Comments : Evaluation leaves ? [Y] : -1.14 = Y with no axiom at all (the
%            shape of ARI455_1); the goal alone decides it.
%------------------------------------------------------------------------------
tff(product_value, conjecture, ? [Y: $real] : $product(14.25, -0.08) = Y).
%------------------------------------------------------------------------------
