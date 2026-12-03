%------------------------------------------------------------------------------
% File     : monotonic_ueq.p
% Domain   : Typed first-order (TF0)
% Problem  : Distributivity of scalar multiplication over two sums
% English  : (k + l)(u + w) = (ku + lw) + (lu + kw) in a module whose
%            vector addition is associative and commutative.
% Status   : Theorem
% Comments : No variable is a whole side of an equation: both sorts are
%            monotonic and erased as they are, and the erased problem is
%            unit equality.
%------------------------------------------------------------------------------
tff(scalar_type, type, scalar: $tType).
tff(vector_type, type, vector: $tType).
tff(sadd_decl, type, sadd: (scalar * scalar) > scalar).
tff(vadd_decl, type, vadd: (vector * vector) > vector).
tff(smul_decl, type, smul: (scalar * vector) > vector).
tff(k_decl, type, k: scalar).
tff(l_decl, type, l: scalar).
tff(u_decl, type, u: vector).
tff(w_decl, type, w: vector).
tff(vadd_comm, axiom, ![U: vector, V: vector]: vadd(U, V) = vadd(V, U)).
tff(vadd_assoc, axiom,
    ![U: vector, V: vector, W: vector]: vadd(vadd(U, V), W) = vadd(U, vadd(V, W))).
tff(smul_vadd, axiom,
    ![A: scalar, U: vector, V: vector]: smul(A, vadd(U, V)) = vadd(smul(A, U), smul(A, V))).
tff(smul_sadd, axiom,
    ![A: scalar, B: scalar, U: vector]: smul(sadd(A, B), U) = vadd(smul(A, U), smul(B, U))).
tff(expand, conjecture,
    smul(sadd(k, l), vadd(u, w)) = vadd(vadd(smul(k, u), smul(l, w)), vadd(smul(l, u), smul(k, w)))).
%------------------------------------------------------------------------------
