% Each implication adds one predicate to the SInE frontier.
fof(base, axiom, leaf).
fof(step1, axiom, (leaf => middle)).
fof(step2, axiom, (middle => goal)).
fof(unreached, axiom, (other | unused)).
fof(target, conjecture, goal).
