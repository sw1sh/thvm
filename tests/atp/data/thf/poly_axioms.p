% Status   : Unsatisfiable
thf(p_type, type, p: !> [A: $tType] : $o).
thf(positive, axiom, ! [T: $tType] : (p @ T)).
thf(negative, axiom, ! [T: $tType] : (~ (p @ T))).
