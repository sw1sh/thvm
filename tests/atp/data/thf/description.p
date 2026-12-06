thf(p_type, type, p: $i > $o).
thf(a_type, type, a: $i).
thf(fact, axiom, p @ a).
thf(unique, axiom, ! [X: $i] : ((p @ X) => (X = a))).
thf(goal, conjecture, ((@- [X: $i] : (p @ X)) = a)).
