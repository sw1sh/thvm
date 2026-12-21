# Resolution with an isolated variable

A clause such as `Z = f(X) | p(X)` forces `p(X)` in a domain with two
different elements. If `p(X)` were false at some `X`, every `Z` would have
to equal the same `f(X)`. This argument fails in a one-element domain.
It also fails for `Z = f(Z) | p(X)`.

The [direct search](../../tools/atp_cli/isolated.c) uses a ground
disequality or two different double-quoted objects from the problem.
For example, consider this input in the Thousands of Problems for Theorem
Provers (TPTP) language.

```tptp
cnf(diff,axiom,a != b).
cnf(rule,axiom,(Z = f(X) | p(X))).
cnf(deny,axiom,(~p(c) | ~q(c))).
cnf(fact,axiom,(Z = g(X) | q(X))).
```

Resolving `rule` with `deny` gives `Z = f(c) | ~q(c)`. Superpose this
clause into a copy with fresh variables at `f(c)`. Instantiate the two
independent variables with `a` and `b`, then factor the duplicate
`~q(c)`. The result `a = b | ~q(c)` resolves with `diff` to give
`~q(c)`. The same three inferences with `fact` close the proof.

## Keeping the remaining literals unchanged

The search indexes positive two-literal clauses by predicate. A rule
can remove a literal from a negative clause when its predicate matches
and the equality still has a free variable on one side. The variables
in all surviving literals stay fixed.

For example, `Z = f(X) | p(w(X,Z),X)` can resolve against
`~p(Y,c) | ~r(c)`. The local `Y` can take the entire term `w(c,Z)`.
No `Z` survives outside the equality. The same match is unavailable for
`~p(Y,c) | ~r(Y)` or `~p(Y,Y)`. After one literal disappears a different
variable may become local, so the search checks again after each removal.

A successful search replays its matches against the original clause
numbers. The writer emits resolution, superposition and the final
resolution against the same disequality for each removal. An input
equation that directly identifies distinct objects can close by one
resolution. A universally quantified equation with an isolated variable
can skip the first resolution.

## Object names and bounds

`"red"` and `"green"` are distinct objects. Ordinary constants `red` and
`green` need an explicit reason to differ. The solver recovers object
spellings from the input renaming table and checks that they occur as
terms in the loaded clauses. The proof uses
`introduced(theory,[distinctness_axiom],[])`. Both strict checker profiles
confirm the two spellings independently against the original problem.

The untyped default portfolio limits this search to 1.5% of the wall
budget and at most 150 milliseconds. It considers at most 512 rules,
five negative literals per target and 16 variable indices per input
clause. It inspects up to 250,000 term nodes for object witnesses.
If no proof is produced, the other strategies retain the remaining time.

[Solver tests](../../tests/atp/atp_inproc_isolated.sh) cover explicit
and implicit witnesses, dependent arguments, repeated variables,
renamed objects and one-element models. The
[checker tests](../../tests/atp/native_distinct_objects.sh) also change
the source, role, problem and object spellings.

The [finite-model test](../../tests/atp/atp_inproc_isolated_models.sh)
generates 1,152 inputs independently. For each interpretation of the
functions on two elements, it builds the smallest predicate satisfying
the positive clause. Every other interpretation of that predicate can
only make the negative clauses harder to satisfy. Any model rules out a
refutation. If there is no such model, the test still requires an
independent native replay for each direct proof.
