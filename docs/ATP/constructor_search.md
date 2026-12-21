# Constructor witnesses for recursive equations

A negative unit such as `join(X,X) != s(s(o))` excludes every assignment
to `X`. To refute it, FindProof can choose one assignment and compute
both sides. For example, take the following problem.

```prolog
cnf(zero,axiom,join(o,Y)=Y).
cnf(step,axiom,join(s(X),Y)=s(join(X,Y))).
cnf(goal,negated_conjecture,join(X,X)!=s(s(o))).
```

With `X = s(o)`, the left side becomes `s(join(o,s(o)))` and then
`s(s(o))`. The two occurrences of the variable share one value. Changing
the target to `s(s(s(o)))` prevents this join.

## Search

The [constructor lane](../../tools/atp_cli/constructor_search.c) runs on
untyped unit equations. Two rules must distinguish constructors at the
same argument of a defined function. The lane uses the original left
sides as patterns. A pattern may contain variables and constructors
below its root. Each variable on a right side must occur on the left.

The lane tries ground goals first. To search a variable goal it groups
argument and result positions linked by the equations. For example,
the nested `s(X)` links the argument of `s` to the occurrences of `X`
in the step rule. It enumerates witnesses by total constructor count,
using these groups to avoid unrelated terms. The groups only guide the
search. No sort or freeness assumption enters the proof.

Equal ground applications share a node. Each node remembers its
normal form and how to reach it, either by evaluating its arguments or
by applying a matching equation at the root. When both sides meet,
the writer emits the goal instance and reconstructs just the required
rewrites. Repeated root computations can cite the same derived equation.
The final step removes the reflexive disequality. The independent
checker reads the original problem and these ordinary TPTP inferences.

## Limits and replay

The default unit-equational portfolio tries this once before launching
workers. It allows 0.8% of the wall budget, capped at 0.20 seconds.
`bin/tptp_inproc --ueq-lane=constructor --proof` gives the lane the
full requested wall. The search handles up to 512 clauses, 256 symbols,
arity eight and 32 variables per clause. It tries up to 31 constructor
nodes beyond the minimum tuple size and stores fewer than 262,144
distinct applications. A cycle, unsupported input or spent budget
leaves the remaining portfolio available. Failed enumeration says
nothing about satisfiability.

`tests/atp/atp_inproc_constructor.sh` checks ground arithmetic, repeated
variables, nested list patterns, a cycle, a changed rule and replay
through both the standalone lane and the two-worker schedule.
