tff(def, axiom, ! [U:$int] : ($less(U,0) | ! [V:$int] : ($less(V,0) | (d(U,V) <=> m(U,V) = 0))), file('input', definition)).
tff(rule, axiom, ! [U:$int] : ($less(U,0) | p(U)), file('input', guarded)).
tff(zero, axiom, ~ $less(0,0), file('input', zero_guard)).
tff(unit, plain, p(0), inference(resolution, [status(thm)], [rule,zero])).
tff(goal, conjecture, p(0), file('input', goal)).
tff(negative, negated_conjecture, ~ p(0), inference(negated_conjecture, [status(cth)], [goal])).
tff(close, plain, $false, inference(resolution, [status(thm)], [unit,negative])).
