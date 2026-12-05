% Status   : Theorem
thf(list_type, type, list: $tType > $tType).
thf(id_type, type, id: !> [A: $tType] : (A > A)).
thf(id_def, definition, id = (^ [A: $tType, X: A] : X)).
thf(goal, conjecture, ! [T: $tType, Y: list @ T] : ((id @ (list @ T) @ Y) = Y)).
