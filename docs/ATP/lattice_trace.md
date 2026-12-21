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

The recorder enforces the same step and deadline bounds as direct
output and has space for 32,768 saved terms. If a limit is reached,
the lane discards the incomplete certificate. [The regression
suite](../../tests/atp/check_order_trace.sh) checks parent order,
reachability and uniqueness of generated equations in addition
to strict proof replay.
