%------------------------------------------------------------------------------
% File     : lam_instance_false.p
% Domain   : Higher-order (TH0)
% Problem  : A lambda term that is an axiom's only by capturing its variable
% Status   : CounterSatisfiable
% Comments : ^ [X] : (times @ (p @ X) @ (s @ X)) is the axiom's
%            ^ [X] : (times @ F @ (s @ X)) only with F := p @ X, which
%            captures X.  Model: nat = {0, 1}, times @ A @ B = A, p and s
%            the identity, sum @ G = c exactly when G is constant.
%------------------------------------------------------------------------------
thf(nat_type, type, nat: $tType).
thf(c_type, type, c: nat).
thf(times_type, type, times: nat > nat > nat).
thf(sum_type, type, sum: ( nat > nat ) > nat).
thf(p_type, type, p: nat > nat).
thf(s_type, type, s: nat > nat).
thf(sum_times, axiom,
    ! [F: nat] : ( ( sum @ ^ [X: nat] : ( times @ F @ ( s @ X ) ) ) = c ) ).
thf(goal, conjecture,
    ( sum @ ^ [X: nat] : ( times @ ( p @ X ) @ ( s @ X ) ) ) = c).
%------------------------------------------------------------------------------
