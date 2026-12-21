# Ground lattice order

On unit-equality input the `lattice-order` lane in
[tools/atp_cli/lattice_order.c](../../tools/atp_cli/lattice_order.c) tries
to refute one ground disequality. It recognizes the two binary operations
by absorption. Commutativity, associativity and absorption must be
available for both operations. Missing idempotence is derived by
rewriting the inner absorption in `f(x,g(x,f(x,x))) = x` to obtain
`f(x,x) = x`. Either choice of meet works by duality. A law can be given in either direction. A name such as `meet`
has no special meaning.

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

## Checking the result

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
to the three generators.
