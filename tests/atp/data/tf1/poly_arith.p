%------------------------------------------------------------------------------
% File     : poly_arith.p
% Domain   : Typed first-order with arithmetic, polymorphic
% Problem  : The length of a list is not negative
% Status   : Theorem
% Comments : Polymorphic arithmetic is not supported: FindProof gives up.
%------------------------------------------------------------------------------
tff(list_type, type, list: $tType > $tType).
tff(nil_decl, type, nil: !>[A: $tType]: list(A)).
tff(len_decl, type, len: !>[A: $tType]: list(A) > $int).
tff(len_nil, axiom, ![A: $tType]: len(A, nil(A)) = 0).
tff(goal, conjecture, ![A: $tType]: $lesseq(0, len(A, nil(A)))).
%------------------------------------------------------------------------------
