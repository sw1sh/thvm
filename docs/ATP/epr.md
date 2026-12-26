# Effectively propositional problems: Inst-Gen and grounding to SAT

A clause set is effectively propositional (EPR, the Bernays-Schoenfinkel
class) when no function symbol of positive arity occurs: the Herbrand
universe is the finite set of constants, so the problem is decidable by
grounding. Superposition is not a decision procedure here and saturates
slowly on the large hardware (HWV), planning (PLA) and software (SWV)
problems of the class. The `epr` lane decides them by instantiation and a
SAT solver instead, in the manner of iProver.

The engine is `src/fol/instgen.c` (`fol_instgen()`); the lane around it,
its proofs and its model check are `tools/atp_cli/epr.c`. Its tests are
`bin/test_atp_epr` (`tests/atp/test_atp_epr.c`, problems in
`tests/atp/data/epr/`).

## The engine

Two procedures share one clause store, one atom table (an atom's id is its
variable in the CDCL solver of `src/cdcl/`) and one solver:

* **Full grounding.** When the ground instances fit `EPR_GROUND_LITS`
  literals (`THVM_ATP_EPR_GROUND` overrides), every clause enters the solver
  instantiated over the constants. A satisfiable solve is then a Herbrand
  model, an unsatisfiable one refutes the input.
* **Inst-Gen** (Ganzinger and Korovin, "New Directions in Instantiation-Based
  Theorem Proving", LICS 2003; Korovin, "iProver", IJCAR 2008). Each clause
  enters as its ground abstraction, every variable mapped to one fresh
  constant `bot`. While the abstraction is satisfiable, every clause selects
  a literal true in the model, and two selected literals of opposite sign
  whose atoms unify add their clauses' instances under the unifier. An
  unsatisfiable abstraction refutes the input, since every clause is an
  instance of an input clause. Between solves the model extends over the
  atoms of the new instances while each has a true literal, so the solver
  runs again only when an instance is false in the model. A pair of
  selected literals is unified once, and an instance made before is not
  rebuilt: a 64-bit fingerprint names each pair, and each instance by its
  variables' images (a few dozen words, where a SYN8xx clause has some 1700
  arguments). A collision only skips work, so it costs completeness, never
  soundness: a saturation claims nothing. A round that adds
  nothing saturates the set: the input is satisfiable, but the
  abstraction's model is not a model of it, so the lane claims nothing from
  a saturation.

**Fact guards.** A fact predicate is one whose positive occurrences are all
ground unit clauses (the `nextState(constB3, constB4)` and
`succ(s0, s1)` tables of the HWV and SWV problems). The full grounding
instantiates a clause only where its negative literals on fact predicates
hold, joining those literals over the facts, and sizes the grounding the
same way. Elsewhere the clause is true in the least interpretation of the
fact predicates, which every model of the grounded part extends to. This
cuts the groundings of HWV039-1 to HWV049-1 from about 6e6 literals to 2e5,
and of HWV039-2 to HWV049-2 from 1.6e8 to 4.7e6.

**Sorts.** A variable of the full grounding takes the constants of its
inferred sort alone (`src/fol/instgen_ranges.c`, after Claessen and
Sorensson, "New Techniques that Improve MACE-style Finite Model Finding",
2003). Two argument places have one sort when a variable occurs in both; a
sort's constants are those that occur at its places, or any one constant
where none does. `p(X) | q(Y) | r(Z)` with `~p(a)`, `~q(b)` and `~r(c)` has
one instance, not 27. A model of these instances is one of all of them once
an atom with another constant is read at one of the sort's own, which is how
the model check reads it. Under equality a constant joins all its places and
the two sides of an equation have one sort. A clause with a positive equation
on a variable bounds the size of the whole domain, so with one in the input
every variable takes every constant.

**Equality** between constants is axiomatized lazily. Reflexivity enters
up front; an equation and its mirror are one atom, so symmetry needs no
clause. The full grounding repairs each model the solver returns: an
equation false between two constants of one class (the union of the true
equations) gets the transitivity instances along a path of true equations,
and two atoms of a predicate over the same classes with different values
get the substitution instances from one to the other. The facts grow with
the classes: an atom over the classes of a true fact atom becomes a fact,
and the clauses it guards are grounded at it. Each repair adds a clause the
model violates, so the loop ends; a model with no violation is a model of
the axioms. Inst-Gen adds transitivity and the substitution clauses (one per
predicate argument) when the set saturates without them. The n^3
transitivity instances and the substitution instances over n constants are
never all made.

## Answers and proofs

`Unsatisfiable` (or `Theorem`) comes with an unsatisfiable core of ground
instances: a solve under one selector per clause, repeated on the core while
it shrinks. A full grounding still open after 4096 conflicts (`IG_PLAIN`,
doubled at each further solve that runs out of them) goes through the
preprocessing of `src/cdcl/simp.c` ([finite_models.md](finite_models.md)),
whose log gives the core without a second solve: the selectors make every
learnt clause of a hard refutation as long as the clauses it rests on. The
proof prints:

* each input clause of the core with its clausification lineage (the
  front end's `c<k>` records), or as a `file()` leaf when it has none;
* each equality axiom used as `inference(equality_axiom, [status(thm)],
  [theory(equality)])`, valid in every model of equality;
* each instance as `inference(instantiate, [status(thm)], [parent])`;
* `$false` by `inference(sat_refutation, [status(thm)], [...])` from the
  instances, which `tools/proof_check.c` checks by its propositional
  route.

A checked step cites at most `PC_MAX_PARENTS` (1024) records, so a larger
core closes through `inference(conjunction, ...)` records of 1000 instances
each, and `$false` cites those.

The checker builds the final propositional problem from the cited
formulas. It scans the first 32 atom names directly, then indexes them
by symbol and structural hash. A match still requires the same term
structure. Only an equation can exchange its two sides. This also applies
to [AVATAR](avatar.md) conflicts and the auxiliary names introduced for
connectives. The checker allows 131072 names, 131072 clauses and 524288
literal occurrences per step. On overflow this route returns `Unknown`.
A satisfying assignment to the abstraction cannot disprove a step
containing ground atoms of positive arity.

`Satisfiable` (or `CounterSatisfiable`) comes only from the full grounding,
and only once the model is checked against the problem as parsed (the
records of `g_oe_form`, universally closed, the conjecture negated): the
domain is the equality classes of the constants (`bot` left out unless it
is the only constant), a predicate holds of a tuple of classes when its
atom over them is true, and an atom the grounding never made is false.
`fof_model_refusal` refuses a claim the clausification cannot support
(distinct objects, arithmetic, an equality of its own for each sort). A record false in the model leaves the
lane undecided.

## Where it runs

* **In process** (`tools/atp_cli/tptp_portfolio.c`, the FOF and CNF
  portfolio): on EPR input, after the first finite model building
  slice. The default [clausal search](casc_strategy.md#clausal-search)
  can try `cnf-age` first on inputs with at least 4,000 clauses.
  Grounding gets 45% of the remaining wall (at most 40 s). If it
  leaves the problem open, Inst-Gen gets 10% of that same initial
  remainder, or 15% for default clausal search with at least 256
  clauses, capped at 20 s. This leaves time for superposition on
  problems such as MSC015, where Inst-Gen adds one instance per round. At a 15 s wall the lane
  alone decides 38 problems of the EPR gap list by grounding, each within
  4.8 s (7 s with fourteen runs on sixteen cores), and 122 of the guard
  list, 119 of them within 2 s; it refutes 13 gap problems by Inst-Gen, 10
  of them within 1.3 s.
* **Typed input in process.** A TF0 or TFA problem without functions, such
  as the bounded model checking problems HWV036_7 to HWV051_7, is loaded once
  more with guard predicates, which keep it function-free. Grounding gets 25%
  of the wall and Inst-Gen 5%, before any other lane. A model counts there
  too: the guard of a sort holds of its constants and witnesses, so each sort
  cut to its guard makes the model a typed one. The instances know no
  arithmetic, so a TFA problem only gets a refutation
  (`tests/atp/atp_inproc_typed_epr.sh`). Clauses of up to
  `FOL_MAX_LITS` literals stay whole, so a domain closure over the 200 states
  of a bound is one clause.
* **The CLI** (`bin/FindProof`): the `epr` lane (`--epr-slice=2`,
  `THVM_ATP_EPR_SLICE=2`) runs both procedures alone over its wall on EPR
  input and gives up at once on anything else. The concurrent schedule
  launches it right after the finite model builder; the one-core list
  (`SEQ_REST` in `tools/atp_cli/main.c`) runs it third, for 8 s per 120 s
  of wall.

## Clauses with functions

A clause set with functions has no finite grounding, but a refutation often
needs few instances over few terms. The `herbrand` lane
(`tools/atp_cli/herbrand.c`) grounds the clauses over the n cheapest ground
terms, for n from 8 up by half each time, until the instances are
unsatisfiable, the grounding passes its budget or the terms run out. A term
costs one for each symbol of the negated conjecture in it and two for every
other symbol.

The engine takes the chosen terms in `FolIgOpts.terms`, closed under
subterms, and makes each a constant (`src/fol/instgen_terms.c`). A function
term with variables is a derived variable. It takes the chosen terms with its
head in turn, each of which binds the variables below it, before the guards
and the other variables are bound. Under equality, a model that takes `f(s)` and `f(t)` apart although
`s` and `t` are equal gets that instance of congruence. Every instance is one
of the input, so a refutation holds and prints as above, while a model says
nothing about the problem.

In the default schedule the lane has 0.15 s of a 15 s wall after the opening
lanes. It proves 890 of 4,700 first-order and clausal training problems
alone in 3 s, 647 of them within 0.05 s, and among them 35 Ramsey problems of
the GRA domain that neither the other lanes nor Vampire 5.1.2 prove in 15 s.
[higher_order_search.md](higher_order_search.md#ground-instances) runs it on
typed clauses.

## What it does not decide

* Satisfiable problems whose grounding exceeds the budget (the SYN8xx
  problems, of predicates of arity 40 and more): Inst-Gen saturates some
  of them, but a saturation is not a checked model.
* Problems where Inst-Gen progresses slowly: the MSC015 problems (one
  instance per round), the PLA031 planning problems (one 9-ary state
  predicate, whose reachable states a round extends by one step:
  PLA031-1.004 takes 48 s alone), and the SYN8xx and SYO58x refutations,
  whose rounds take a third of a second to a second each. Superposition
  decides most of these.
* Ground instances too hard for the solver within the wall: the
  pigeonhole SYN914-1, and HWV077-1 and HWV083-1, whose first solve does
  not end.
