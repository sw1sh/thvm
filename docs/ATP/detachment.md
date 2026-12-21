# Detachment proofs from conditional equations

The `detachment` lane in
[tools/atp_cli/detachment.c](../../tools/atp_cli/detachment.c) proves
ground instances of propositional formulas encoded as unit equations.
For example, the following input asks for double negation elimination.
All operations here are uninterpreted function symbols.

```tptp
cnf(test,axiom,c(X,X,Y,Z)=Y).
cnf(contract,axiom,t(i(v(X,X),X))=ok).
cnf(weaken,axiom,t(i(X,v(Y,X)))=ok).
cnf(swap,axiom,t(i(v(X,Y),v(Y,X)))=ok).
cnf(lift,axiom,t(i(i(X,Y),i(v(Z,X),v(Z,Y))))=ok).
cnf(arrow,axiom,i(X,Y)=v(n(X),Y)).
cnf(detach,axiom,c(t(i(X,Y)),ok,c(t(X),ok,t(Y),ok),ok)=ok).
cnf(goal,negated_conjecture,t(i(n(n(a)),a))!=ok).
```

The test equation permits a conditional to release its third argument
when its first two arguments are equal. A proof of `t(i(A,B))=ok`
and a proof of `t(A)=ok` therefore give `t(B)=ok`. This is modus
ponens. If the postulates have a different wrapper, the input must
also provide the conditional that turns a postulate into a theorem.

## Search

The engine reads implication as defined by the input. It checks each
required schema by matching the supplied universal equation against it.
Definitions are expanded one occurrence at a time by
[unit_definition.c](../../tools/atp_cli/unit_definition.c), also used
in [lattice proofs](lattice_order.md).

The resulting formulas use negation `n` and disjunction `v`. The
tableau for a target `T` collects alternatives reachable through
disjunctions and pairs of negations. A complementary pair closes a
branch. Otherwise a choice `n(v(A,B))` creates two subgoals. With
`T = v(n(v(A,B)),C)` they are `i(A,C)` and `i(B,C)`. When the
choice is nested, the subgoals are `i(A,T)` and `i(B,T)`. The same
choice is then excluded from further splits on this branch.

Each successful branch constructs a Hilbert proof. For example, to
combine `i(A,C)` and `i(B,C)`, the lifting axiom first gives
`i(v(A,B),v(A,C))`. Swapping the latter disjunction and lifting
`i(A,C)` under `C` gives a path to `v(C,C)`. Contraction yields
`C`. Each composition is itself proved by lifting under the negated
antecedent and applying modus ponens. The engine interns formulas and
reuses proofs across branches.

## Restricted premises

A different conditional can require an original postulate for one
of its arguments. A derived theorem cannot fill that position unless
there is an explicit rule making it a postulate.
[detachment_chain.c](../../tools/atp_cli/detachment_chain.c) pairs the
fixed premise with each matching fact and keeps its original citation.
Either premise can be fixed. A rule with one premise is already a
transition. One queue starts at the positive facts and the other at
the goal. They take turns expanding a term of least cost. The cost
is derivation depth plus the number of distinct subterms. For example,
the two copies of `g(a)` in `f(g(a),g(a))` count once, giving cost
three before adding depth. This lets a rule such as contraction use
a large repeated argument without paying twice for it.

Each side renumbers variables by first occurrence, filters instances
of earlier states with a separate code tree and indexes expanded terms
in a substitution tree.

A candidate from the opposite tree must unify using disjoint variable
numbers. The search joins the two paths and applies their transitions
in order from the original fact.
The two premises and the result of an application share one substitution.
Variables can disappear in the backward search, so each application is
reconstructed with a fresh unifier. The final theorem must match the
original goal.

## Two derived premises

When the entire rule has the form `t(i(X,Y)), t(X) => t(Y)`, both
arguments can be earlier conclusions. The connective, wrapper and
order of conditions come from the input. The
[condensed detachment search](../../tools/atp_cli/detachment_pair.c)
keeps one substitution tree of active formulas and another of their
antecedents. A new implication can serve as both major and minor
premise, with independent variables in each use.

The search unifies an antecedent with the other formula and retains
the most general result. Each pass tries up to 1,048,576 pairs or keeps
16,383 formulas before looking for a path. The pair limit bounds work
when most results are redundant. A code tree checks whether a stored
theorem already covers the result. It checks again before activating a theorem,
since a more general formula may have arrived in the meantime. If a
stored theorem already covers the whole consequent, no instantiation
can give a new result. The implication is still usable as a minor
premise.

When a consequent matches the ground goal, the same bindings turn its
antecedent into a request for a minor premise. The search looks up the
request among all stored theorems and indexes unmatched requests for
new arrivals. A hit still requires detachment with fresh variables and
a check of the actual result against the goal.

For Horn clauses the first pass limits derived intermediate formulas to
15 symbols. Inputs and direct matches of the goal are exempt. If the
pass defers any formulas, the search tries bounds of 19 and 29, then
the ordinary term limit. Each pass starts with empty indices. All use
the same wall deadline.

If forward search and composition both miss, the Horn search works
backward from the goal. It unifies each request with the consequent of
an input or selected implication. The resulting antecedent is a new
request. The queue prefers shallow requests with few distinct subterms.
It checks each request against all stored theorems, including those
waiting for selection. A match starts a forward reconstruction with
fresh variables at each application. It must still derive the goal.

The search considers up to 2,048 implications and follows at most 32
links. In the first pass, if any formula was deferred, it visits at most
1,024 requests to leave time for wider formulas.

Only the ancestors of a result that matches the goal are emitted.
Replay recomputes each unifier and instantiates the conditional and both
premises together.

## Composition of implications

For a target `i(a,b)`, the prover checks for a proof of the schema
`i(i(X,Y),i(i(Y,Z),i(X,Z)))` in the same search. If available, each
established implication can also serve as an edge from its antecedent
to its consequent. The two queues search from `a` and `b`, reusing the
variable separation and path joining code for restricted premises.
The endpoints themselves need no proof.

To compose `i(A,B)` and `i(B,C)`, the prover applies the transitivity
schema to the first implication and detaches the second. It rebuilds
a most general result along the path and checks it against the target.
This can use a theorem learned by the forward search. A binary
connective alone does not justify composition.

## Predicate chains on a common subject

For a disequation between constants the
[monadic search](../../tools/atp_cli/detachment_monadic.c) recognizes
conditional rules such as these.

```tptp
cnf(test,axiom,c(X,X,Y,Z)=Y).
cnf(left,axiom,p(item)=red).
cnf(right,axiom,q(item)=blue).
cnf(next,axiom,c(p(X),red,r(X),green)=green).
cnf(both,axiom,c(pair(r(X),q(X)),pair(green,blue),a,b)=b).
cnf(goal,negated_conjecture,a!=b).
```

A node records both a unary predicate and a constant value. A backward
traversal marks the nodes that can contribute to the target equation.
For each ground subject, a forward queue adds its facts and fires a
rule once all positions in its test agree. Each subject has a fresh
identifier on both the nodes and the counters, so a fact about one
subject cannot satisfy a test on another. Tuple tests must have the
same constructor and arity on the two sides. Each conditional symbol
must have its own test equation.

The search reconstructs just the selected ancestors. Each condition
is rewritten in one position, including repeated uses of the same
fact, before reducing the conditional itself.

## Replay

The certificate contains the original clauses, substitution instances
and single equality rewrites. A use of modus ponens instantiates the
conditional, rewrites both conditions in turn and applies the test
equation after each. The proof concludes by rewriting the original
disequation to a reflexive one. No tableau rule is required by the
checker.

With `THVM_ATP_PROOF_SHORTEN=1`, a fact used as a rewrite rule
can cite the general equation directly. Matching at the condition
or the goal determines its instance. The conditional that contains
the condition still needs its own substitution. This saves proof
rows without changing the number of equality rewrites.

The ordinary unit equality portfolio tries the method before forking.
It gives the search 0.008 of the wall budget up to 0.20 seconds.
An incomplete search falls through to the other strategies.
`bin/tptp_inproc --ueq-lane=detachment --proof FILE` runs the method
alone. In this mode a refused input or an open branch gives
`GaveUp` while time remains.

[tests/atp/atp_inproc_detachment.sh](../../tests/atp/atp_inproc_detachment.sh)
checks proof replay, changes to the laws, branching chains with a
missing transition and all 570 two-atom formulas
of at most seven symbols. Four truth-table bits per formula provide
an independent oracle in the test.

## Ordinary Horn clauses

The first-order portfolio can use the same search directly on clauses
in conjunctive normal form (CNF), including those produced from
first-order formulas. Consider these two premises and a
rule of modus ponens.

```tptp
cnf(detach,axiom,(~holds(link(X,Y)) | ~holds(X) | holds(Y))).
cnf(fact,axiom,holds(a)).
cnf(arrow,axiom,holds(link(a,b))).
cnf(goal,negated_conjecture,~holds(b)).
```

Resolving the rule with the arrow leaves `~holds(a) | holds(b)`.
The fact gives `holds(b)`, contradicting the goal. The search represents
each rule by nested conditions internally. The
[Horn proof writer](../../tools/atp_cli/det_horn.c) emits instances,
ordinary resolutions, and rewrites by explicit function definitions.
It uses the original clause numbers, including for the final negative
unit. The proof never assumes a conditional operator or a truth constant.

For a mixed problem with up to 2,048 clauses, the
[premise selector](../../tools/atp_cli/det_premises.c) can use a subset
of the rows. It resolves up to four propositional guards per row against
complementary input units. For example, `~active | holds(a)` needs an
explicit proof of `active`. The output cites both parents. A missing
guard leaves the row out. The selector keeps a rule over a unary
predicate, units over that predicate and optionally function definitions.
It tries the definitions first for a quarter of the probe budget.
A rule that spells implication as `v(n(X),Y)` can also supply the
connectives for the four-law search. That search checks all four laws
and the detachment rule before using them.

The [guard tests](../../tests/atp/atp_inproc_guarded_detachment.sh)
cover both signs, omitted premises, function definitions and the
expanded rule. They also check that the resulting proof fails if the
cited problem loses a necessary premise.

The `horn-detachment` probe requires unary predicates, a single negative
unit, and rules with up to two conditions, including a binary detachment
rule. It allows up to 6% of the wall budget, capped at one second.
An unsupported rule or unsuccessful derivation leaves the clausal
portfolio available.
[The regression](../../tests/atp/atp_inproc_horn_detachment.sh)
changes the predicate, target and antecedents, checks both strict replay
modes and compares 570 formulas with their independent truth tables.
