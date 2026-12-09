%------------------------------------------------------------------------------
% File     : abs_closure.p
% Domain   : Higher-order (TH0)
% Problem  : What every reflexive relation above r relates is r or equal
% Status   : Theorem
% Comments : The witness P := ^ [U, V] : ((r @ U @ V) | (U = V)) is the
%            conclusion abstracted over X and Y, no term of the problem and
%            no comprehension constant; the abstractions of the
%            conjecture's formulas (THVM_ATP_THF_ABSTRACTIONS) supply it
%            (after SEV074^5).
%------------------------------------------------------------------------------
thf(r_type, type, r: $i > $i > $o).
thf(goal, conjecture,
    ! [X: $i, Y: $i] :
      ( ( ! [P: $i > $i > $o] :
            ( ( ( ! [U: $i, V: $i] : ( ( r @ U @ V ) => ( P @ U @ V ) ) )
              & ( ! [U: $i] : ( P @ U @ U ) ) )
           => ( P @ X @ Y ) ) )
     => ( ( r @ X @ Y ) | ( X = Y ) ) ) ).
%------------------------------------------------------------------------------
