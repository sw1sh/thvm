%------------------------------------------------------------------------------
% File     : poly_th1.p
% Domain   : Higher-order (TH1)
% Problem  : A polymorphic identity
% Status   : Theorem
% Comments : Polymorphism (TH1) is outside the encoding: FindProof gives up.
%------------------------------------------------------------------------------
thf(id_type, type, id: !> [A: $tType] : (A > A)).
thf(id_def, axiom, ! [A: $tType, X: A] : ((id @ A @ X) = X)).
thf(a_type, type, a: $i).
thf(goal, conjecture, (id @ $i @ a) = a).
%------------------------------------------------------------------------------
