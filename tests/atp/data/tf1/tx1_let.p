% Status   : Theorem
tff(a_type, type, a: $i).
tff(goal, conjecture,
    !>[A: $tType]: ![X: A,P: $o]:
      $let(pick: !>[B: $tType]: ($o * A * B) > A,
           pick(T,C,Y,Z) := $ite(C,Y,X),
           pick($i,P,X,a) = X)).
