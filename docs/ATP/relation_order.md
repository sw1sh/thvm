# Order proofs in relation algebras

The `relation-order` lane in
[relation_order.c](../../tools/atp_cli/relation_order.c) starts from
an equational presentation of union, complement, relational composition
and converse. It needs one ground disequality. It identifies the operations
from the equations, checks both possible directions of each input law
and requires a consistent renaming of its variables. No predicate or
function name is significant.

## Deriving the first laws

Write `j` for union, `m` for intersection, `n` for complement, `p` for
composition and `t` for converse. The input specifies an associative,
commutative union, the partition equation, the definition of intersection
and definitions of the universal and empty relations `u,o`.

```
x = j(n(j(n(x),n(y))),n(j(n(x),y)))
m(x,y) = n(j(n(x),n(y)))
u = j(x,n(x))
o = m(x,n(x))
```

Composition must be associative with right identity `e`, and distribute
over union in the first position. Converse must be an involution that
preserves unions and reverses the factors of a composition. The last
input identity is

```
j(p(t(x),n(p(x,y))),n(y)) = n(y).
```

A diagram on free variables closes instances of the converse and
identity equations. This lets the search use `e` in the last identity
to derive idempotence of union on complements. Another diagram includes
the iterated complements of a variable and the two bounds. Partition,
associativity and commutativity can then give double negation and
idempotence on arbitrary elements. Distribution in the second position
is sought by closing a diagram on the converses of sums and products.

## Using the lattice laws

The next diagram compares the complement of each union or
intersection with the dual operation on the complements. Partition
makes the intersection a summand of the first factor. Folding
an extra copy of that summand gives absorption. Its dual, together
with the derived semigroup laws for intersection, supplies the
[lattice order search](lattice_order.md) with its basis. The proof
writer cites the new equations at the points where the search
instantiates them. Ground equalities in the input give additional
edges in both directions.

Converse preserves order by the union equation, and complement
reverses order by De Morgan's law. Composition preserves order in
each argument by the two distribution equations. When both factors
change, the proof changes one at a time and uses transitivity.

On free variables, closing these rules under the converse involution
gives preservation of bounds and intersections. To prove preservation
of complement, partition `t(n(x))` at `t(x)`. The shared part maps
back to a term below both `x` and `n(x)`, so it is empty. The other
part lies below `n(t(x))`. The same argument on `t(x)` gives the
reverse inclusion. The ground search instantiates each resulting law
from its proof on free variables.

## Moving factors across an inequality

Applying converse to the input cycle law on the arguments `t(y),t(x)`
gives the other cycle law. With the convention `j(a,b) = b` for
`a <= b`, both laws express a bound on a product.

```
p(t(x), n(p(x,y))) <= n(y)
p(n(p(x,y)), t(y)) <= n(x)
```

If `p(x,y) <= z`, reversal under complement lets the search replace
`n(p(x,y))` on the left by `n(z)`. Partition also turns
`m(x,y) = o` into `x <= n(y)`. This lets order propagation use the
same laws for disjointness and inclusion. Applying the cycle laws at
the universal relation gives annihilation by the empty relation on
both sides.

## Restricting a product

The prover derives a Boolean inequality by partitioning
`m(j(x,y),n(y))` at `x`. Its part outside `x` lies below both
`j(x,y)` and its complement. The other part lies below `x`.

To bound `m(p(x,y),z)`, split `y` at `p(t(x),z)` and distribute the
product over the two pieces. The cycle law puts the second product
below `n(z)`. The Boolean inequality therefore bounds the original
intersection by the first product. Splitting the left factor gives a
second modular inequality. Applying both in turn gives the Dedekind
inequality.

```
m(p(x,y),z) <= p(m(x,p(z,t(y))),m(y,p(t(x),z)))
```

The search instantiates this inequality when a product appears under
an intersection. Using the identity as a factor in the modular law
also proves `x <= p(p(x,t(x)),x)`.

Products that overlap their converses introduce additional places to
apply associativity. For example, the proof can replace
`p(t(x),p(x,y))` by `p(p(t(x),x),y)` and then use an input bound
`p(t(x),x) <= e`. This lets the modular inequalities establish
preservation of intersection by a functional relation.

An additional positive premise with one variable can supply a ground
equation at `e`. For example, disjointness of `p(x,y)` and
`p(x,n(y))` for all `y` gives a bound at `y = e` from which a cycle
law yields functionality. The instance cites the universal premise.
Ground premises are used with their original arguments.

## Domains and subidentities

An element below `e` is a subidentity. Inserting a left identity
before one operand of an intersection makes the right modular law
applicable. For instance,

```
m(x,y) = m(x,p(e,y)) <= p(m(e,p(x,t(y))),y).
```

If `p(x,u) = x`, then `p(x,t(y)) <= x`. This yields a restriction
by the subidentity `m(e,x)`. If two products share a suffix, the
search also tries the same bound on their intersection with the
suffix. Associativity and the input bounds can then reduce both
domain constraints. A second use of the modular law bounds
`m(p(x,u),e)` by `x` when `x <= e`. De Morgan's law and the Boolean
inequality above extend these comparisons to relative complements.

Intersecting a product with `u` also allows Dedekind's inequality
to restrict an intermediate factor when the input contains a
vector equation `p(v,u) = v`. For sums of complements, the search
places the same bound on the intersection created by De Morgan's law.

Unary and binary function applications outside the relation
signature admit congruence. Both directions of each argument
comparison must be proved before the enclosing applications can be
equated. Equality of the applications alone gives no information
about their arguments.

The [trace recorder](lattice_trace.md) keeps the terms used by
each diagram across resets and emits only the ancestors of the final
contradiction.

## Explaining equalities

[Congruence closure](../../tools/atp_cli/equation_diagram.c) stores a
forest of equivalence classes. It attaches the smaller class to the
larger, recording the two terms that caused the merge. A hash table on
the operation and current argument representatives identifies
applications that have become congruent.

To explain an equality, the prover splits the path at the last merge
and reconstructs the earlier paths to its two recorded terms. An
equation instance cites its actual source. A congruence step rewrites
one argument at a time from a reflexive equality. The search derives
reflexivity by rewriting the identity equation with itself. This
produces a certificate of ordinary instances and rewrites that
`FindProof --check` can verify without running the search again.

## Running the lane

The portfolio tries this search before the workers start, with 0.008
of the wall time up to 0.20 seconds. Failure leaves the other searches
available. To give it the full time limit, run

```bash
bin/tptp_inproc --ueq-lane=relation-order --proof --wall=5 input.p
```

[The regression tests](../../tests/atp/atp_inproc_relation_order.sh)
use renamed operations, reversed equations and missing laws. They
require strict replay of each successful proof with the fallback
prover disabled.
