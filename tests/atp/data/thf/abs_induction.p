%------------------------------------------------------------------------------
% File     : abs_induction.p
% Domain   : Higher-order (TH0)
% Problem  : Induction on an atom of the conclusion
% Status   : Theorem
% Comments : The induction predicate P := ^ [N] : (q @ (f @ X @ N)) is the
%            conclusion's atom abstracted over N, no term of the problem
%            and no comprehension constant; the abstractions of the
%            conjecture's formulas (THVM_ATP_THF_ABSTRACTIONS) supply it
%            (after ANA129^1).
%------------------------------------------------------------------------------
thf(nat_type, type, nat: $tType).
thf(z_type, type, z: nat).
thf(s_type, type, s: nat > nat).
thf(f_type, type, f: nat > nat > nat).
thf(q_type, type, q: nat > $o).
thf(induction, axiom,
    ! [P: nat > $o] :
      ( ( ( P @ z )
        & ! [N: nat] : ( ( P @ N ) => ( P @ ( s @ N ) ) ) )
     => ! [N: nat] : ( P @ N ) ) ).
thf(base, axiom, ! [X: nat] : ( q @ ( f @ X @ z ) ) ).
thf(step, axiom,
    ! [X: nat, N: nat] : ( ( q @ ( f @ X @ N ) ) => ( q @ ( f @ X @ ( s @ N ) ) ) ) ).
thf(goal, conjecture, ! [X: nat, N: nat] : ( q @ ( f @ X @ N ) ) ).
%------------------------------------------------------------------------------
