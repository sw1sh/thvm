% First clause requires transitive closure and congruence, second predicate congruence.
fof(deep_eq, axiom, ! [X] : (h(X) != b | b != c | f(h(X)) = f(c))).
fof(deep_pred, axiom, ! [X] : (h(X) != b | ~p(f(h(X))) | p(f(b)))).
% Different rigid variables make this clause essential. X = a, Y = b proves the goal.
fof(bridge, axiom, ! [X,Y] : (h(X) != h(a) | ~edge(h(Y)) | edge(h(a)))).
fof(seed, axiom, edge(h(b))).
fof(target, conjecture, edge(h(a))).
