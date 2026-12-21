# Recording an order proof

[The trace recorder](../../tools/atp_cli/lattice_trace.c) discards
unused derivations before formatting the certificate for
[lattice order](lattice_order.md) and [relation algebra](relation_order.md).

A local term number belongs to one diagram. The next diagram may
reuse that number for a different expression. The recorder copies
terms on first use and saves the copy number in the local slot. A
new local term clears that slot. A saved term refers to its children
by their saved numbers. Variables retain their argument indices.
A term table shares structurally identical expressions across
diagrams. A second table maps each ordered pair of terms to its first
positive proof. The final negated step always keeps its own row.

For a rewrite, the recorder follows the rule parent through any
chain of instantiations and cites the general equation. Matching it
at the rewritten position supplies the substitution. The first
parent still records the context in which the rewrite took place.

A fresh-variable diagram and the ground search share a trace but
keep separate local slots. Unfolding definitions can introduce
expressions outside the order language. Those rows carry the original
printed clause and both references. The writer emits them only when
the proof needs them and frees the text even on failure.

Each recorded row stores two terms, the sign and one or two parent
references. Positive references name earlier rows. Negative references
name the actual input clauses. Starting at the final disequality, one
backward pass marks every referenced row. A forward pass then prints
the marked rows in dependency order, assigning consecutive names and
emitting input clauses on demand.

With [proof shortening](shortening.md#during-proof-output) enabled,
the writer indexes the marked positive equations by both endpoints.
It can redirect a reversed equation to its earlier copy. For a target
`f(c) = d` it can also use an earlier `f(a) = d` and `a = c` in a
single rewrite. It follows the one differing argument until it finds
a rule for the changed subterm. Two differing arguments prevent descent.

Both citations must already belong to the proof and precede the target.
The backward traversal prefers cheaper parents and charges zero for a
parent another retained step already requires. A final traversal drops
unused rows. The search stops after 65,536 candidate visits or 3 ms,
whichever comes first, and uses at most a tenth of the time remaining
after reserving 2 ms for output. When no time is available the writer
uses the original trace.

When a rewrite changes one side of a reflexive equation, the result
can serve as a rule in a larger expression. In that case the shortener
can cite the original rule directly at the inner position. This also
removes the reflexive equation when no other step needs it.

The context of a rewrite can also be an explicit instance of a more
general equation. For example, from `f(g(X),X) = X` and `g(Y) = Y` the
writer can prove `f(a,a) = a` directly. It can omit `f(g(a),a) = a`
because one substitution for `X` works across both sides. A target
such as `f(a,a) = b` fails that test.

When the rule only matches after instantiation, the writer first
tries exchanging the roles of the two equations. It can also use
the recorded instance to justify a superposition directly. For
example, `f(g(X),X) = X` and `g(a) = b` give `f(b,a) = a`. The
instance `f(g(a),a) = a` supplies the substitution for the first
parent. The rule has a separate substitution shared by its two
faces. The writer follows the one changed branch and checks both
faces at a position occupied by a function or constant in the
general equation. It stops at variables. This keeps the explicit
instance when the rewrite lies inside a substituted variable.

The same matcher tries the final rule on up to four earlier versions
of its first parent, following the original citations. For example,
`f(X,Y) = Y` can turn `f(g(a),a) = b` into `a = b` in one step even
if the recorded proof first simplified `g(a)`. Only the final rule
remains in that step. A discarded parent survives if another result
still uses it.

The writer reconstructs small saved terms once in the term heap, uses
the [unit demodulation matcher](../../tools/atp_cli/unit_demod.c) on
the two proposed parents and the result, then restores the heap.
It skips negative clauses, unfolded text, conditional terms and
equations over 256 symbols. This pass shares the same 3 ms allowance.

The recorder enforces the same step and deadline bounds as direct
output and has space for 32,768 saved terms. If a limit is reached,
the lane discards the incomplete certificate. [The regression
suite](../../tests/atp/check_order_trace.sh) checks parent order,
reachability and uniqueness of generated equations in addition
to strict proof replay.
