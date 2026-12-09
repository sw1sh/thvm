%------------------------------------------------------------------------------
% File     : abs_closure_false.p
% Domain   : Higher-order (TH0)
% Problem  : What every reflexive relation above r relates is r (false)
% Status   : CounterSatisfiable
% Comments : As abs_closure.p without the equality: X and X are related by
%            every reflexive relation, r need not be.  The abstractions of
%            the problem's formulas must not prove it.
%------------------------------------------------------------------------------
thf(r_type, type, r: $i > $i > $o).
thf(goal, conjecture,
    ! [X: $i, Y: $i] :
      ( ( ! [P: $i > $i > $o] :
            ( ( ( ! [U: $i, V: $i] : ( ( r @ U @ V ) => ( P @ U @ V ) ) )
              & ( ! [U: $i] : ( P @ U @ U ) ) )
           => ( P @ X @ Y ) ) )
     => ( r @ X @ Y ) ) ).
%------------------------------------------------------------------------------
