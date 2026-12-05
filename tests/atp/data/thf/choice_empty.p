% Status   : CounterSatisfiable
% An empty predicate places no constraint on its choice.
thf(p_type, type, p: $i > $o).
thf(empty, axiom, ! [X: $i] : ~ (p @ X)).
thf(goal, conjecture, p @ (@+ [X: $i] : (p @ X))).
