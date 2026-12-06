thf(p_type, type, p: $i > $o).
thf(a_type, type, a: $i).
thf(b_type, type, b: $i).
thf(c_type, type, c: $i).
thf(first, axiom, p @ a).
thf(second, axiom, p @ b).
thf(outside, axiom, ~ (p @ c)).
thf(distinct, axiom, a != b).
thf(goal, conjecture, p @ ((@@- @ $i) @ p)).
