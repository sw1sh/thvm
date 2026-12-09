%------------------------------------------------------------------------------
% File     : lam_instance.p
% Domain   : Higher-order (TH0)
% Problem  : A lambda term of the conjecture is an instance of an axiom's
% Status   : Theorem
% Comments : ^ [X] : (times @ (p @ X) @ X) is ^ [X] : (times @ (F @ X) @ X)
%            with F := p; the encoding states the equation between their
%            lifted symbols (after ITP132^1).
%------------------------------------------------------------------------------
thf(nat_type, type, nat: $tType).
thf(c_type, type, c: nat).
thf(times_type, type, times: nat > nat > nat).
thf(sum_type, type, sum: ( nat > nat ) > nat).
thf(p_type, type, p: nat > nat).
thf(q_type, type, q: ( nat > nat ) > $o).
thf(sum_times, axiom,
    ! [F: nat > nat] :
      ( ( q @ F )
     => ( ( sum @ ^ [X: nat] : ( times @ ( F @ X ) @ X ) ) = c ) ) ).
thf(q_p, axiom, q @ p).
thf(goal, conjecture, ( sum @ ^ [X: nat] : ( times @ ( p @ X ) @ X ) ) = c).
%------------------------------------------------------------------------------
