# Partial orders on terms

An ordering diagram can reach a comparison whose answer follows from
earlier comparisons. `src/fol/tpo.c` records those comparisons for a
single path. It implements the relations in Vampire's
`Kernel/PartialOrdering.cpp` and the term lookups in
`Kernel/TermPartialOrdering.cpp`.

`FolTpo` stores up to 16 terms and a matrix of their relations. A new
term first gains every relation the configured ordering can decide
without a substitution. Adding a comparison stores its converse and
closes the matrix under transitivity. For instance, knowing that
`x > y` and `y = z` decides `x > z`. A query can also compare one or
both unknown terms with the recorded ones. The subterm property then
gives `f(x) > z` without adding `f(x)` to the matrix.

The exits of a comparison are greater, equal and neither. Open terms
can be incomparable. Taking the third exit for `x` against `y` tells us
that `x` cannot be greater than or equal to `y`. The reverse comparison
can still take either the greater or the third exit. The matrix keeps
these one-sided exclusions separate from strict ordering and from
known incomparability.

A query returns an answer only when the relation fixes one exit.
An inconsistent extension fails. The context also sets `stop` if
the term bound prevents an extension. In forward ground joinability
this bound abandons the redundancy test and keeps the equation.

The lexicographic path ordering diagram stores a predecessor and its
exit in one byte per node. A zero byte marks the root. When a variable
comparison first needs a decision, the diagram follows these links
and reconstructs the matrix. It only records links inside a new tree
of comparisons. The tree inherits its entry path, and the paths of
existing continuations stay unchanged. Redirecting a branch leaves
the predecessor terms and links intact. A failed or inconclusive
lookup leaves the ordinary comparison in place.

`tests/atp/test_fol.c` covers transitive closure, external terms,
the converse of an exclusion and saturation of the matrix. See also
[the clausal engine's ordering diagrams](vampire_trace.md).
