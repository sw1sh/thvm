% Status   : CounterSatisfiable
tff(p_type, type, p: $o > $o).
tff(bool_fact, axiom, ![P: $o]: p(P)).
tff(goal, conjecture, ![A: $tType,X: A,Y: A,Z: A]: (X = Y | X = Z | Y = Z)).
