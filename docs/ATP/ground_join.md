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

## Conditional equations

A clause `X = Y | s = t` offers a second way to prove a ground
instance of `s = t`. The match must bind both variables. If they
differ, the clause gives the equality. If they agree, congruence
closure must independently prove the same equality from `X = Y`.
For example, consider

```text
I = J | w(w(A,I,U),J,V) = w(w(A,J,V),I,U)
```

With `U = read(A,J)` and `V = read(A,I)`, equal indices imply
equal payloads. The two sides then agree. With unrelated payloads
that inference fails, even if the indices have different names.
Distinct names need not denote distinct objects.

A positive ground equation such as `a1 = w(a0,i,v)` can expose the
outer application of a named term. Matching opens one application at
a time and retains the original clause as a premise. The search
never has to expand the entire input into trees.

## Denied predicates

In a problem with at most 64 clauses, the pass also tries resolving
`~ok(c)` against a clause such as `ok(T) | l(T) != r(T)`. One match
must bind the whole predicate and leave a ground disequality. The
first proof step records that resolution.

The search rewrites both terms from the children up, using the
positive unit equations in their input direction. It records each
distinct ground instance once. After a sweep that added instances,
it tests the original disequality against all of them by congruence
closure. Each test registers every parent term before merging
classes. This matters when a new instance contains an application of
terms identified in an earlier sweep.

For example, deriving `t = f(t)` may reduce `t` to `u` and then
`u` to `f(u)`. Those equations suffice by congruence even though
further rewriting would keep adding copies of `f`. The search stops
at 64 sweeps, 64 instances, depth 64 or 32,768 node visits, subject to
the same time limit.

## Replay

The proof cites the input or derived disequality and an `instantiate` step
for each used equation instance. When repeated arguments make a term
large, a fresh constant can name a ground block. Definitions use only
input symbols and earlier names. The checker verifies each definition
and each instantiation separately.

For a conditional equation, `instantiate` records both alternatives
in the original order. A separate `consequence` records the chosen
equation. The checker requires an exact ground disjunct and verifies
that the other equation contradicts its negation.

The last `consequence` cites the disequality, any original equations
used to expose terms, the fresh definitions and the ground equations. The checker uses ground congruence closure on those parents
alone. It requires exactly one negative equality. Applications with
the same name and different arities remain distinct. If a large input
exceeds the clause serializer, the proof can cite the original clausal
unit directly after matching it against the loaded clause.

Run `bash tests/atp/atp_inproc_ground_join.sh` with `bin/tptp_inproc`
and `bin/FindProof` built. It exercises reversed, repeated and nested
sites, conditional equations in both orders, nonterminating rewrites,
oversized inputs and altered proofs. `bin/test_fol` checks symbol
arity in congruence closure.
