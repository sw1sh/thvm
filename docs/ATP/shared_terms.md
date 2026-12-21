# Walking shared first-order terms

Substituting a term for two occurrences of the same variable can give
both occurrences the same heap handle. After 30 substitutions of the
form `x -> f(x,x)`, the result can have 30 constructor cells with more
than two billion symbol occurrences. A traversal that pushes both
children at each level takes time proportional to the expanded tree.

## Equality, occurrence checks, matching and unification

`src/term/memo.c` provides a table for a single traversal. Structural
equality, one-way matching and unification record ordered pairs of
constructor handles. The occurs check records a single handle because
the variable and the substitution stay fixed during that check. These
operations visit children depth first. In an acyclic term, the first
visit to a pair finishes before its next occurrence. On failure the
whole operation returns immediately.

Matching must still bind a pattern variable when the target has the
same variable number. It descends on the first visit even for identical
handles. Unification dereferences both terms before looking up a pair.
A successful pair remains unified as the substitution grows. The
table is discarded before backtracking, garbage collection or rollback
of temporary heap cells.

The first 256 constructor visits use the ordinary stack alone. A longer
walk opens a linear-probing table. Each hit compares both keys in full.
A table holds at most 65,536 entries with at least half the slots free.
If growth fails or the table reaches its bound, the walk continues
without saving new entries.

## Knuth-Bendix ordering

The production comparator in `src/kbo/_.c` accumulates weight and
variable balances while finding the lexicographic decision. At a shared
head, equal leading arguments cancel. The stack stores only the pairs
of siblings still to the right. When two heads or arities differ,
the comparator weighs those subtrees and reads the precedence result.
On the way back up it adds each remaining sibling pair to the running
balances. A nonzero weight difference takes priority over the inner
comparison. Counts of positive and negative variable balances enforce
domination at each level, including cases where later siblings restore
equal counts.

This avoids rescanning the first unequal argument once per ancestor
on long chains of equal weights. The recursive reference comparator
still computes each decision from scratch for differential testing.

## Rewriting and goal coverage

`thvm_rewrite_step` checks whether the replacement at the matched
position equals the old subterm. An equal replacement in a child
allows the scan to continue with the next sibling. A real change
propagates through every enclosing constructor. Rebuilding the context
therefore needs no further equality tests.

The goal-directed critical pair score in `src/atp/cp_weight.c` measures
how much of a goal a pattern matches. Once the pattern matches a
subterm, none of its descendants can cover more symbols. For two
patterns with shared variables the first match also constrains the
second. The search skips descendants of a successful left match only
if the same substitution can cover the entire right goal. Otherwise
a smaller left match might permit a larger right match. A size outside
the unsigned score range disables that pruning.

## Ground joining

In `src/atp/ground_join.c` a leftmost, outermost rewrite step prepares a
preorder array for its whole subject. Each lookup uses the span of the
current subterm. The cursor advances by one when descending and skips a
whole span on a cached normal form or an opaque node. The first rewrite
ends the step. The new subject receives its own array.

If a subject exceeds the flat buffer, the step uses the direct rule
scan. A full candidate list or a depth limit during index lookup also
falls back to a direct scan at that position. The model order, rule
order, exclusion and root protection are the same in both scans.

## Checks

`tests/atp/test_unify.c` builds two independent copies of a shared
expression. It checks matching, variable identity, occurrence through
another binding, and a clash after a large shared prefix. It also checks
that a nested unification using a larger variable table cannot add an
out-of-range slot to the small substitution's undo log.

`tests/atp/test_kbo_linear.c` compares the production and reference
orders on random terms and structured ties. It checks variable
cancellation, direction reversal and the two production paths with
and without subtree memoization. The 100,000-level case exercises the
iterative paths without calling the recursive oracle.

`tests/atp/test_atp_deep.c` compares the indexed ground join walk with
a separate lookup at each position. It checks the resulting heap,
normal-form cache and traversal counters, including skips before a
later redex. `tests/atp/test_atp_deep_cp.c` exercises the full critical
pair path with 20,000 and 100,000 levels.

`tests/atp/test_rewrite.c` checks a child that rewrites to itself before
a sibling changes. `tests/atp/test_atp.c` checks that the two goal
patterns agree on bindings, including a better match below the root.
