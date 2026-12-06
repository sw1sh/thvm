thf(p_type, type, p: !> [A: $tType] : (A > $o)).
thf(select_type, type, select: !> [A: $tType] : ((A > $o) > A)).
thf(a_type, type, a: $i).
thf(select_description, axiom, !> [A: $tType] : ! [P: A > $o] :
    ((select @ A @ P) = (@@- @ A @ P))).
thf(singleton, axiom, !> [A: $tType] : ! [X: A] :
    ((p @ A @ X) => (! [Y: A] : ((p @ A @ Y) => (Y = X))))).
thf(fact, axiom, p @ $i @ a).
thf(goal, conjecture, ((select @ $i @ (p @ $i)) = a)).
