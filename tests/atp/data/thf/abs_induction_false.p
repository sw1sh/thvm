%------------------------------------------------------------------------------
% File     : abs_induction_false.p
% Domain   : Higher-order (TH0)
% Problem  : Induction on an atom of the conclusion, without the base case
% Status   : CounterSatisfiable
% Comments : abs_induction.p without its base case: q false everywhere is a
%            model of the axioms and not of the conclusion, so the
%            abstractions of the conjecture's formulas must not prove it.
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
thf(step, axiom,
    ! [X: nat, N: nat] : ( ( q @ ( f @ X @ N ) ) => ( q @ ( f @ X @ ( s @ N ) ) ) ) ).
thf(goal, conjecture, ! [X: nat, N: nat] : ( q @ ( f @ X @ N ) ) ).
%------------------------------------------------------------------------------
