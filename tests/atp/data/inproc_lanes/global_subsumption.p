fof(left, axiom, (p(a) | q(a))).
fof(right, axiom, (~p(a) | r(a))).
fof(target, axiom, (q(a) | ~r(a) | s(a))).
fof(deny, axiom, ~q(a)).
fof(goal, conjecture, s(a)).
