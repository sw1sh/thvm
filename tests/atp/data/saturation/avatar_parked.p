% Satisfiable, by infinite models only: no extensionality axiom makes a1
% and a2 equal when they agree at every index (a reduced SWV549-1.004).
% Under AVATAR the saturation parks clauses that a conditional clause
% subsumes or rewrites; with that clause in the final saturated set they
% are redundant, and the saturation certifies a model.
cnf(read_over_write, axiom, select(store(A, I, E), I) = E).
cnf(read_other, axiom, ( I = J | select(store(A, I, E), J) = select(A, J) )).
cnf(swap, hypothesis,
    store(store(a1, i1, select(a2, i1)), i2, select(store(a2, i1, select(a1, i1)), i2))
  = store(store(a2, i1, select(a1, i1)), i2, select(store(a1, i1, select(a2, i1)), i2))).
cnf(goal, negated_conjecture, a1 != a2).
