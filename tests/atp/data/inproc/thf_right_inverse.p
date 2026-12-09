% A left identity and a left inverse of an associative operation are also
% right ones.  The conjecture is first-order inside THF, so the in-process
% portfolio proves it by completion, naming the goal's ground subterms
% (sFlat0 = inv(sk0)) after Skolemizing the conjecture.
thf(e_type, type, e: $i).
thf(inv_type, type, inv: $i > $i).
thf(mul_type, type, mul: $i > $i > $i).
thf(right_inverse, conjecture,
    ( ( ! [X: $i, Y: $i, Z: $i] :
          ( ( mul @ ( mul @ X @ Y ) @ Z ) = ( mul @ X @ ( mul @ Y @ Z ) ) )
      & ! [X: $i] : ( ( mul @ e @ X ) = X )
      & ! [X: $i] : ( ( mul @ ( inv @ X ) @ X ) = e ) )
   => ! [X: $i] : ( ( mul @ X @ ( inv @ X ) ) = e ) )).
