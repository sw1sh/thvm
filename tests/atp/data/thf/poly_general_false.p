% Status   : CounterSatisfiable
thf(p_type, type, p: !> [A: $tType] : $o).
thf(i_only, axiom, p @ $i).
thf(goal, conjecture, ! [T: $tType] : (p @ T)).
