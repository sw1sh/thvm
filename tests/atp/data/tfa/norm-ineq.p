tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(c_type, type, c: $int).
tff(r_type, type, r: $o).
tff(branches, axiom, $less(b,a) | ~ $less(a,$sum(c,1))).
tff(b_bound, axiom, $less($sum(a,1),b)).
tff(c_bound, axiom, $less(a,c)).
tff(goal, conjecture, r).
