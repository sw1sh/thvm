# Ground lattice order

On unit-equality input the `lattice-order` lane in
[tools/atp_cli/lattice_order.c](../../tools/atp_cli/lattice_order.c) tries
to refute one ground disequality. It recognizes the two binary operations
by absorption. Commutativity, associativity and absorption must be
available for both operations. Missing idempotence is derived by
rewriting the inner absorption in `f(x,g(x,f(x,x))) = x` to obtain
`f(x,x) = x`. The proof writer uses commutativity to put either
argument order of each absorption law into this form. Either choice of
meet works by duality in a pure lattice. A lattice law can be given in
either direction. A name such as `meet` has no special meaning.

## Finding an argument

A term gets a number after its arguments. The diagram starts with the
subterms of the goal. The queue holds comparisons `x <= y`. It starts
with reflexivity, the two projections from each meet and the two
injections into each join. It closes the diagram under transitivity
and the following implications.

```
x <= a    x <= b               a <= y    b <= y
------------------             ------------------
x <= meet(a,b)                 join(a,b) <= y
```

Each comparison records its first justification. Each parent entered
the queue earlier. If both directions of the goal follow, the queue can
stop immediately.

Each term indexes the meet and join applications that mention it.
When a new comparison arrives, only those parents can gain a common
bound. Bit sets of predecessors and successors give the missing
transitive comparisons. Adding an equation resumes the queue at its
previous position. A later term also checks for bounds that were
already present when it entered the index.

Additional identities can connect terms incomparable in the free
lattice. The engine first substitutes the goal constants, then the
goal subterms. For each intermediate expression it computes two sets,
the goal subterms below it and the goal subterms above it. Up to 64
subterms fit in one word per set. Whitman's comparison for lattice words
computes these sets from the innermost operations out. For a meet, the
lower set is the intersection of its arguments' lower sets. The upper
set starts as the union of their upper sets. A goal join enters it if
either argument is in that set, and a goal meet enters if both are.
A join uses the dual computation.

For an instance `l = r`, every term below `l` is below every term
above `r`, and conversely with the roles exchanged. If a pair is new,
the engine keeps the actual ground equation, including its original
argument order. It closes the diagram and repeats the search while
new comparisons appear, within the same substitution limit. On each
pass the upper set for a meet includes the known upper bounds of every
meet added to it. This propagates earlier equations even to terms
that precede that meet in the diagram. Lower sets work dually.

For each goal endpoint `a * b`, the engine also tracks comparisons
with `a + b` when space permits, and conversely for a join endpoint.
These extra terms do not enlarge the substitution domain. For example,
the first application of a law may establish `t <= a + b`, making
`t * (a + b)` interchangeable with `t` in a second application.
A further pass keeps instances that expose an intermediate expression
at a goal endpoint. The bounds guide selection only. Every comparison
used for a proof must follow in the diagram of explicit terms and
instantiated equations.

When the goal contains a nested meet such as `a * (b * c)`, projecting
one operand out gives `a * b` or `a * c`. The search also considers
those terms in their enclosing contexts and treats nested joins dually.
Given `x <= y + z`, it looks for `x * y` and `z + (x * y)` in the
diagram. If both are already represented, it adds `y * (x + z)` as
a comparison target. The two expressions need not be comparable.
For example, with three different atoms in the five-element diamond
they give different atoms. Only explicit order inferences or instances
of the input equations can connect them.

A separate substitution pass combines the participating projected
terms with the original constants. The original pass and this one
share the same limits on assignments, terms and time.

## Unique complements

[tools/atp_cli/lattice_complement.c](../../tools/atp_cli/lattice_complement.c)
recognizes the complement equations and the conditional statement that
a complement is unique. It checks the repeated variables, both bounds
and both else arms of the encoded conditional. In the following formulas
`*` denotes meet, `+` denotes join and `c` denotes complement.

The solver first tries to prove the orthomodular decomposition for
two free variables. It also tries the order dual.

```
t = x * y
x = t + (x * c(t))
```

The search instantiates the additional lattice laws on `x`, `c(t)`
and `t + c(x)`. It tests whether the proposed right side and `x` are
both complements of `c(x)`. The ordinary order proof must establish
the identity before any ground instance can be used.

The identity gives a useful rule for a disjunction that covers the top.
Suppose `a + b = 1`. Set `t = b * a` and `k = b * c(t)`. Then
`a * k = t * c(t) = 0`. The decomposition gives `b = t + k` and
`t <= a`, so `a + k = a + b = 1`. By uniqueness `c(a) = k <= b`.
Each application schedules a candidate complement. The diagram admits
the equality only after proving both guards. The certificate rewrites
each guard to a reflexive test and applies the input test axiom.

For a goal `x <= y`, search starts from the disjunction `c(x) + y`.
It flattens joins and branches at meets. For instance, if both
`w + a` and `w + b` cover the top, the rule puts `c(w)` below both
`a` and `b`, hence below their meet. The dual branching choices
handle complemented subterms. These choices only select terms for
the diagram. The final proof uses ordinary equality steps throughout.

## Definitions and fixed constants

[tools/atp_cli/lattice_definitions.c](../../tools/atp_cli/lattice_definitions.c)
handles defined operations, ground hypotheses and identities with named
constants. For example, a definition `u(X,Y,Z) = meet(X,join(Y,Z))`
can hide a comparison on either side of the goal. The definition
test requires distinct variables on the left, no other variables on
the right and no recursive occurrence. Unfolding uses simultaneous
substitution and records a single rewrite per occurrence. The input
clauses remain unchanged. The temporary heap is rewound after converting
the results to expression tapes.

The diagram starts with the unfolded conjecture and ground facts. Named
constants in a law stay fixed in every instance. First try assignments
of distinct constants. Then try replacing one argument with a binary
subterm of the ground diagram, using tuples that contain exactly the
constants of the goal. Free lattice comparison and a commutative hash
skip redundant trials. Both filters affect only which equations to
attempt. An admitted equation has to be an exact instance of its source,
using the final rewrite of that source if it was unfolded.

The lane tries at most 64 unfoldings per clause and limits intermediate
clauses to 512 symbol occurrences. An expansion cycle or a clause outside
these bounds ends the attempt without changing the input to other lanes.

## Products and division

A product `p` can have a left residual `l`, a right residual `r`, or
both. [The residual search](../../tools/atp_cli/lattice_residual.c)
identifies each operation from two input identities on three independent
variables. For example, these laws identify a left residual, where
`m` is meet and `j` is join.

```
j(p(x,m(l(x,z),y)),z) = z
m(l(x,j(p(x,y),z)),y) = y
```

The first turns `y <= l(x,z)` into `p(x,y) <= z`. The second works
in reverse. The right residual connects the same product bound to
`x <= r(z,y)`. When both endpoints occur in the diagram the search
checks that the fixed arguments agree, then adds a comparison in
the direction licensed by the input. Each new comparison can in turn
participate in the lattice closure. The proof uses the matching
identity, commutativity and the earlier comparison. A definition
hiding a product or residual is expanded one occurrence at a time.

For diagrams of at most 64 terms the search also stores triples
`(a,b,c)` meaning `p(a,b) <= c`. For example, the occurrence of
`l(a,c)` supplies the triple `(a,l(a,c),c)` by reflexivity and the
left adjunction. Lowering a factor or raising the upper bound gives
another triple. In the first position lowering a factor uses the
right residual, and in the second position it uses the left. A
supplied unit law on either side converts a triple with that unit
to an ordinary comparison on the remaining terms, and conversely.
These operations can use products absent from the ground input.
Only the products on a successful path need terms in the proof.
Larger diagrams use direct conversions between existing terms.

Associativity, when present, gives another way to connect triples.
For example, from `p(a,b) <= m` and `p(m,t) <= c`, obtain
`p(a,p(b,t)) <= c`. If the diagram contains `l(a,c)` but lacks
`p(b,t)`, keep the equivalent triple `(b,t,l(a,c))`. The reverse
association works the same way using right division.

Two further identities may be supplied independently. If
`j(x,y) = r(x,l(j(x,y),x))` and the diagram proves `x <= y`, then
`r(x,l(y,x)) = y`. This turns `p(w,l(y,x)) <= x` into `w <= y`.
The other identity, `j(x,y) = l(r(x,j(x,y)),x)`, works on the other
side. Each application needs the actual inequality and the identity.

If both identities, both adjunctions, a common unit `e` and
associativity are present, an open diagram can ask for more laws.
A [separate diagram](../../tools/atp_cli/lattice_residual_unit.c)
uses a fresh variable `x` and no ground premises. It tries to prove
`l(x,x) = e`, `r(x,x) = e` and `l(x,e) = r(e,x)`. Each success
becomes a reusable equation in the same certificate. For instance,
the second law converts `p(w,x) <= x` to `w <= e`. The third
allows the factors to be swapped in a product bounded by the unit.
It does not imply commutativity.

Write `n(x) = l(x,e)`. If the diagram is still open, try a second
free diagram on `x`, `n(x)` and their joins with the unit. It checks
the products `p(n(x),n(n(x)))` and `p(n(n(x)),n(x))` against `e`.
Each proved equality can be instantiated on the ground residuals.
The certificate includes its derivation, followed by the instances
that actually contribute to the answer. No inverse law for general
elements is assumed.

Before opening the second diagram, add the division into the unit
of each product already known to be below it. These terms let an
associative step cross a nested product. The quotient can then
participate in further comparisons even when it did not occur in the
original expression.

For a small set of arguments the final pass pairs a first factor
`p(x,n(x))` with a second factor `n(n(y))` from a different term.
It starts with arguments of input residuals at the unit, then adds
constants, up to four terms in total. Divisions associated with
known comparisons and joins can connect these products to the
original goal. This step only adds terms and instances of already
proved equations. A comparison still needs a derivation.

A third free diagram introduces independent variables `x,y`. Its target
is the exchange of the particular factors `p(x,n(x))` and `n(y)`.
It compares multiplication on either side of the joins of `y` and
`n(y)` with the unit. When both orders are proved equal it can use
the result on matching products and when passing through a left
residual. The search never exchanges two arbitrary factors.

## Proving compound equalities

[Factor normalization](../../tools/atp_cli/lattice_residual_factors.c)
uses the two maps `F(x) = p(x,n(x))` and `G(x) = n(n(x))`. It
first computes candidate normal forms on both sides of the goal.
For example, the first component of `p(F(x),G(y))` is a candidate
for `F(x)`. The second component is a candidate for `G(y)`.

Matching candidates trigger separate searches on two free variables
for the exact equations the normalization would use. These include
`p(F(x),G(x)) = x`, the projections of a pair and preservation of
each required binary operation under each map. To test preservation
of division the diagram includes the product bound defining that
division. A missing derivation stops the attempt.

A successful proof instantiates the derived equations at each
operation. It normalizes the two components at each node, sharing
proofs for repeated subterms. The common product rewrites back to
both original terms and closes the ground disequality.

## Checking the result

The [trace recorder](lattice_trace.md) shares equal terms and
equations across the fresh-variable and ground searches. It prints
only the ancestors of the final disequality. The same dependency
check covers definition expansion and conditional terms.

The proof writer expands `x <= y` to `meet(x,y) = x` or
`join(y,x) = y` as required by its consumer. For example, the
transitivity argument from `x <= z` and `z <= y` expands to

```
meet(x,z) = x
meet(x,meet(z,y)) = x
meet(meet(x,z),y) = x
meet(x,y) = x
```

The two forms are interconverted by absorption and commutativity.
Each proof step is an ordinary instance or a single rewrite. The
final two inequalities rewrite the negative input to a reflexive
disequality. Standard trivial inequality removal gives the empty
clause. The prover includes the original clausification records and
publishes the proof only after the stream closes successfully. Both
CLI paths delimit the certificate with the SZS output start and end
records for a Proof.

The default portfolio allows 0.008 of the wall clock, at most 0.20 s,
before trying a finite countermodel. The search is bounded by 384
terms per diagram, 256 retained equations and 131072 assignments
in the ground search. Failure,
an unsupported input or an exhausted budget leaves the other searches
available. An open diagram makes no claim of satisfiability.

`tests/atp/atp_inproc_lattice_order.sh` exercises both directions of
the basis, dual distributivity, missing laws, malformed complement
guards, nested defined operations, fixed arguments and false goals. It
replays the proofs with the strict checker and the fallback prover
disabled. `tests/atp/test_atp_fmb.c` compares the bit sets with explicit
closure and checks all resulting inequalities under every assignment
of three generators in the five-element diamond. It also checks each
comparison in the complement diagrams under every Boolean assignment
to the three generators. A separate test interprets every comparison
and product bound of a residual diagram on all 4096 assignments of
three binary relations on two points. It computes the largest residuals
by enumerating all sixteen candidates for each pair.
