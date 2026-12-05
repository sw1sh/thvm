tcf (s_type, type, s: $tType).
tcf(p_type, type, p: s > $o).
tcf(q_type, type, q: s > $o).
tcf(c_type, type, c: s).
tcf(step, axiom, ! [X: s]: ! [Y: s]: ~p(X) | q(Y)).
tcf(seed, axiom, p(c)).
tcf(goal, conjecture, q(c)).
