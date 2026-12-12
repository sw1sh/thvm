tff(a_type, type, a: $int).
tff(b_type, type, b: $int).
tff(c_type, type, c: $int).
tff(r_type, type, r: $o).
tff(f_type, type, f: $int > $int).
tff(p_type, type, p: $int > $o).
tff(s_type, type, s: $o).
tff(branches, axiom, $less(b,a) | ~ $less(a,$sum(c,1))).
tff(b_bound, axiom, $less($sum(a,1),b)).
tff(c_bound, axiom, $less(a,c)).
tff(f_def, axiom, ! [X:$int] : (f(X) = $sum(X,1))).
tff(int_less_irreflexive, axiom, ! [X:$int] : (f(X) != a | p(X) | s)).
tff(control_neg, axiom, ~p(b) | ~s).
tff(goal, conjecture, r).
