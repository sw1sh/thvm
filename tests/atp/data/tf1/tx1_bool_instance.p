% Status   : Theorem
tff(id_type, type, id: !>[A: $tType]: A > A).
tff(identity, axiom, ![A: $tType,X: A]: id(A,X) = X).
tff(goal, conjecture, ![P: $o,Q: $o]: (id($o,P) = id($o,Q) | (P <=> ~Q))).
