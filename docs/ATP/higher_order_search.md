# Higher-order search

`src/hol/` searches for proofs of THF problems (the higher-order form of the
TPTP language) on their lambda terms, without the first-order encoding that
[higher_order.md](higher_order.md) describes. Vampire 5.1.2's higher-order
mode and lambda-superposition are the models. `tools/atp_cli/hol_lane.c`
reads the problem and holds the lanes, `tools/atp_cli/hol_proof.c` prints a
refutation and `tools/atp_cli/pc_hol.c` checks it.

The input is TH0: simple types, `$o` inside terms, choice (`@+`) and no
arithmetic. A polymorphic problem enters as type instances of its formulas
(`thf_mono.c`). Definite descriptions (`@-`) are refused, and so is anything else
the reader does not know. A search that
runs out of clauses starts over with more rules (`hol_wider`): first with atoms
that have a variable at the head eligible beside larger ones, then with every
inference and larger bounds on unification. A lane whose last search ends too
gives up: the calculus is incomplete as run, so it never claims a model.

Run one lane alone with `THVM_TPTP_LANE=hol-base` (or `hol-deep`, `hol-abs`,
`hol-lazy`, `hol-ground`), with changed fields as `hol-base,depth=3,prim=2`.
`THVM_TPTP_TRACE=1` prints the lane's counts and `2` every given clause and
model.

## Terms

Terms are hash-consed, eta-short and beta-normal; bound variables are de
Bruijn indices. The constructors simplify the connectives: truth values,
double negation, a formula beside its negation, and a quantifier over a
variable that does not occur. A chain of conjunctions or disjunctions is
sorted and holds each part once, so formulas that differ only in order or
repetition are one term.

## The search

A given-clause loop with one queue by age and one by weight. A literal is an
equation or an atom.

- **Clausification on the fly.** A connective or quantifier at the top of a
  literal is taken apart as soon as it surfaces, with Skolem terms for
  witnesses. A formula that would multiply the clauses gets a name.
- **Unification** solves flex-rigid pairs by imitation and projection to a
  bounded number of steps (`depth`) and returns a bounded number of unifiers.
  Pattern problems have one solution and cost no step. A pair still open at
  the bound stays in the conclusion as a negative equation (`open`), and so
  do clashes of Boolean or function type (`ext`). A predicate variable that
  should be true at some arguments is tried as the constant predicate and also
  left as a condition: a function by cases, `H x = ite (P x) (F x) (G x)`,
  needs a test `P` that later steps find.
- **Inferences**: resolution, superposition into rigid subterms and prefixes
  of applications, equality resolution, factoring, and equality factoring.
- **Predicate variables**: an atom with a variable head is instantiated with
  projections, equations of its arguments, negation and, by lane, the other
  connectives and the quantifiers (`prim`), or with a goal literal in which
  terms are abstracted (`abstract`).
- **Argument congruence**: `F = X | C` for predicates with a variable on one
  side also gives `(F @ Y) = (X @ Y) | C`. Its instances may reduce to
  something larger, so no rewriting may take the literal back, and with
  `grow` an atom with a variable head stays eligible beside larger atoms.
  Cantor's theorem needs both.
- **Choice**: each closed choice term that occurs gets its instance of the
  axiom of choice, and a function shown injective gets an inverse.
- **If-then-else** (`test`): a function by cases needs a term that decides, and
  most problems have none. For each type `t` that a function variable yields,
  the witness of `? [Z] : ((A => (Z = X)) & (~A => (Z = Y)))` is such a term,
  and the two clauses for `A` true and false follow from its axiom.
- **Splitting**: clauses fall apart into components under a SAT solver, as
  in [avatar.md](avatar.md). The search ends when the propositional clauses
  have no model.
- **Simplification**: rewriting with oriented unit equations and unit
  literals, subsumption, definitions unfolded before the search, and Boolean
  subterms split into cases.

- **Premise selection** (`sine`): the search starts from the conjecture and
  the hypotheses and adds the formulas that share their rarer symbols, to the
  given depth. When it runs out of clauses it selects one step further, and
  then everything.

The Knuth-Bendix order compares terms with applied variables as they stand,
which substitution can turn around. Orientation is therefore checked again
on each instance used for rewriting. With `fluid=2` an applied variable stands
for any term, so only a side that holds it can be the larger one, and an
equation of functions keeps its arguments: `(d @ (e @ G) @ X) = (G @ X)` is
then also used from right to left. Diagonal arguments over a coded function
space need that (COM024^5, SYO219^5).

## Ground instances

`hol-ground` (`tools/atp_cli/hol_ground.c`) runs no inferences. It takes the
clauses whose atoms are first-order: a symbol applied to all its arguments,
down to variables of base type and to closed terms of any type, which count
as constants. These go to the search over the smallest ground terms that
[epr.md](epr.md#clauses-with-functions) describes, with the type of each
variable as a guard when there are several. The instances behind a refutation
become clauses again and every ground literal a component, so the proof has
the same steps as any other. The Ramsey problems of the GRA domain, which
have one function and need some 400 instances, take 0.03 s.

## In the default schedule

At a wall of 15 s the lanes run three times: for 0.04 to 0.1 s each before
the first-order encoding, 0.35 s each (`hol-ground` 0.3 s) after its opening
probes, and 0.6 s each after its first saturation. The slots scale with the
wall. The later rounds change a field or two, since a lane that runs again
only repeats its search for longer. A problem of 256 formulas or more has
its own slots, for the lanes with premise selection: `hol-lazy` alone proves
all that the lanes prove together on the 176 large training problems. The
tables are `HOL_SLOTS` and `HOL_LARGE_SLOTS` in `tools/atp_cli/hol_lane.c`.
`FindProof` runs all rounds before the encoding.

The problem is read once, for at most a tenth of the wall, and each lane
starts from a copy (`hol_copy`).

The lanes also take the wall that nothing else can use (`hol_run_rest`): all
rounds run again with their slots scaled to fill it, or until they run out of
clauses themselves. That happens when the schedule ends early, as on small
problems whose encodings all saturate, and when the first-order encoding is
refused as too large, as on ITP problems whose beta normal form passes 4
million nodes (`TH_NODE_MAX`). A problem that the opening had no time to read
then gets half of the remaining wall for it. `tests/atp/atp_inproc_thf_rest.sh`
checks both. A last round (`HOL_LAST`) follows with `test=1` and `fluid=2`,
which the earlier rounds leave out: on the training problems that take the
lanes over 2 s they prove nothing more in a second each.

A refutation of the first-order encoding is a proof about the encoding's
symbols, which strict replay knows only in the shapes of
[higher_order.md](higher_order.md#strict-certificate-replay). It names the
formulas it needed, though, and the lanes often refute those alone at once: in
the in-process solver `hol_reprove` runs the opening's slots on the cited
formulas, the definitions and the conjecture, and prints that proof in place
of the first. It takes 0.02 s when it succeeds and at most 0.33 s. When the
first proof needed every formula, the lanes have failed on the same problem
already and it stays. `tests/atp/atp_inproc_thf_reproof.sh` checks both.

## Proofs

Each step follows from finitely many ground instances of its parents, and
the search records them: the terms put for the variables, the witnesses, and
the instances of quantified formulas. The proof prints them, so a checker
needs no search for instances:

| Record | Meaning |
|---|---|
| `a`, `n` | a formula of the problem, the negated conjecture |
| `u` | a formula with definitions unfolded (`ho_unfold`) |
| `k` | the axiom of a witness, `! [Xs] : ((? [Y] : p) => (p with (sk @ Xs) for Y))`, or of a name |
| `x` | an instance of the axiom of choice |
| `d` | a component's definition, `sp = (! [Xs] : lits)` |
| `c` | a clause; `(~ sp)` for each component it assumes |
| `s` | the propositional clause of a split (`ho_split`) |

A step's parents carry their substitution, `c3:[bind(X0,$thf(t))]`, and
`instance($thf(p),$thf(t))` states `(! [X] : (p @ X)) => (p @ t)`. The last
step of a proof with splits, `ho_no_model`, cites propositional clauses
without a model.

`bin/FindProof --check` checks these proofs against the original problem.
Problem formulas are compared after normalization. A type instance cites the
formula it comes from, marked `[type_instantiation]`, and the checker builds the
instances from the problem itself to compare (`tests/atp/native_thf_type_instances.sh`). A new symbol must have
exactly one axiom, a definition or a witness axiom, over older symbols. For
every other step the conclusion's variables become constants and the checker
decides a ground question by congruence closure with beta reduction,
extensionality for functions and Booleans, and case splits. It has its own
terms and shares only the reader with the search. A step it cannot derive
makes the proof `Unknown`.

`tests/atp/test_atp_hol.c` compares the checker with the standard model over
a domain of two: normal forms keep their truth value, definitions keep the
value of their constant, and facts called contradictory have no model there.
`tests/atp/native_thf_search.sh` runs the lanes on theorems and on open
goals, and changes a proof by hand in 23 ways that must all be refused.
`tests/atp/native_ground_terms.sh` does the first for `hol-ground` and its
first-order counterpart.
