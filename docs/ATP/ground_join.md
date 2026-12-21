# Ground equality joins

A unit disequality can contain thousands of copies of the same
difference. With `f(X,Y) = g(Y,X)`, a single instance proves
`f(a,b) = g(b,a)` at every occurrence. The in-process first-order
portfolio checks for this pattern before the model search. This pass
needs proof output and runs for at most 2.5% of the wall budget, capped
at 350 ms.

## Search

`tools/atp_cli/ground_join.c` compares the two ground terms. At a
common head it compares corresponding arguments. At a difference it
tries both orientations of each positive unit equation. Each side
matches independently. Within a side, repeated variables must match
the same term.

A variable shared by both sides can receive two different terms.
The search must first prove those terms equal. For example, with
`h(X,X) = k(X)` the goal `h(f(a,b),f(a,b)) = k(g(b,a))` needs the
instance of `f(X,Y) = g(Y,X)` above. The next instance uses
`X = f(a,b)` on both sides. Congruence then gives the goal.

The search reuses proved pairs in either orientation. It drops a
branch's new pairs if an argument fails. There are at most 128 rules,
64 pairs, and 128 levels of recursion. A missing match or a budget
limit leaves the remaining portfolio available.

## Replay

The proof cites the original disequality and an `instantiate` step
for each used equation instance. When repeated arguments make a term
large, a fresh constant can name a ground block. Definitions use only
input symbols and earlier names. The checker verifies each definition
and each instantiation separately.

The last `consequence` cites the disequality, definitions and
instances. The checker uses ground congruence closure on those parents
alone. It requires exactly one negative equality. Applications with
the same name and different arities remain distinct. If a large input
exceeds the clause serializer, the proof can cite the original clausal
unit directly after matching it against the loaded clause.

Run `bash tests/atp/atp_inproc_ground_join.sh` with `bin/tptp_inproc`
and `bin/FindProof` built. It exercises reversed, repeated and nested
sites, oversized inputs and altered proofs. `bin/test_fol` checks
symbol arity in congruence closure.
