# Fixed points of application

The [fixed-point search](../../tools/atp_cli/fixed_point.c) derives a
contradiction when application laws give every operator a fixed point and
another clause forbids one. It looks for the laws by their terms. The
input chooses the names of the operators.

Write `X Y` for the binary application operation, associating to the left.
The three equations used in the simplest proof are

```text
S X Y Z = (X Z) (Y Z)
B X Y Z = X (Y Z)
I X     = X
```

Given an operator `F`, let `R = S (B F) I`. Three rewrites give a witness.

```text
R R = (B F R) (I R)
    = F (R (I R))
    = F (R R)
```

When the input supplies `K X Y = X` in place of the identity law, the
search uses `I = S K K`. Indeed `S K K R = (K R) (K R) = R`. The two
extra applications of the input laws appear in the proof in place of
the primitive identity step.

The witness contradicts `X != F X`. It also contradicts a pair of clauses
`q(X) | q(F X)` and `~q(X) | ~q(F X)`. The substitution `X = R R`
and the derived equality reduce the clauses to complementary units.
The certificate cites only the input clauses it uses.

## Checking the instances

An operator can carry parameters. For example, the identity head can
be `i(A)` when the equation holds for every `A`. The search tries a
shared parameter and matches the entire proposed instance against the
original equation in either orientation. Both literals of a predicate
clause must match under one substitution. These checks matter when a
parameter also occurs elsewhere in the law.

The ordinary untyped first-order portfolio gives this search 1% of its
wall time, capped at 90 milliseconds, on at most 32,768 clauses. It
tries only a bounded set of candidate application operations and
predicates. The remaining searches handle inputs that lack a law or
fail a match. [The test](../../tests/atp/atp_inproc_fixed_point.sh)
checks renaming, reversed equalities, both forms of the identity,
missing premises, and parameter conflicts.
