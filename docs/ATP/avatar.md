# AVATAR: splitting with a SAT solver

The clausal engine (`src/fol/sat.c`) splits a clause into parts that share
no variable and lets a SAT solver decide which parts hold, after Voronkov,
"AVATAR: The Architecture for First-Order Theorem Provers" (CAV 2014), and
Reger, Suda and Voronkov, "Playing with AVATAR" (CADE 2015). The engine
leaves it off; the `fof-avatar` and `fof-avatar2` lanes turn it on for the
clausal pre-pass (`--fol-avatar=1`, `=2`), and three of the four attempts
of the `sup` lane run with it (`sup-av-max`, `sup-av`, `sup-av-goal`;
[casc_strategy.md](casc_strategy.md) section 3.1). The header of
`src/fol/sat.c` carries the same argument next to the code.

## The calculus

**Split.** A stored clause `C` whose literals fall into `m >= 2`
variable-disjoint components `C_1 | ... | C_m` (no variable occurs in two
of them; a ground literal is a component of its own) is replaced by its
components. Each component `C_g` gets a propositional guard `a_g`, read
"`C_g` holds", and is stored under the assumption set `{a_g}`. The case
analysis goes to the SAT solver as the split clause
`~(/\A) | a_g1 | ... | a_gm`, where `A` is the assumption set `C` itself
was derived under. `C` stays in the store as a provenance record and is
never given. A component that is already named (the same literals up to
order and variable names, held by a live clause) reuses its guard. When a
fresh ground unit component `L` is split while its complement `~L` already
owns a live guard `g_opp`, splitting also records the direct 1-step resolution
refutation `~g_L | ~g_opp` in the SAT solver and prefers a non-conflicting
fresh component for the initial model extension. Under
`--fol-avatar=2` only input clauses and descendants of the conjecture are
split. Under `--fol-sac=1` (`THVM_FOL_SAC=1`, Wolfram Language
`"SplitAtActivation" -> True`), splitting is deferred from clause generation to
clause activation (after forward demodulation and forward subsumption
resolution), avoiding guard allocation for passive clauses that are never
activated.

**Assumptions.** Every conclusion carries the union of its parents'
assumption sets. A clause `D` under `B` may subsume or demodulate a clause
`C` under `A` only when `B` is a subset of `A`: then `/\B -> D` makes
`/\A -> C` redundant exactly as `D` makes `C` redundant without
assumptions.

**Closure.** An empty clause with no assumptions refutes the input. An
empty clause under `A` refutes the branch `A`: the solver receives the
refutation clause `~(/\A)`, and the empty clause, which subsumes every
clause under a superset of `A`, sweeps that branch out of the store. When
the split and refutation clauses together are unsatisfiable, every branch
is refuted and the run ends `ATP_PROVED`.

**Activation.** While they are satisfiable, the solver's model selects the
branch combination the saturation works on. A clause is active when every
guard of its assumption set is true in the model. An inactive clause is
parked: it is neither given nor an inference partner, and it returns to
both pick queues when a later model makes it active again (a clause given
before re-enters as not given, so it redoes the inferences it missed).

A split extends the model without calling the solver, since its fresh
guards occur in no other clause of the guard theory. When one of its
components is already named and true, or its parent assumptions do not
hold, every fresh guard is false; otherwise the fresh component holding
the earliest literal is true and the others false, the left branch first
as in SPASS's splitting rule. One branch of each split is worked at a time,
and the other components wait parked. The model moves after every
refutation clause (the refuted branch held in the current model, so the
model must move or the theory closes) and after a split of named
components that the current model falsifies.

**Soundness.** A clause `C` under `A` stands for `/\A -> C`, with `a_g`
read as the universal closure of `C_g`. Because the components share no
variable, the closure of `C_1 | ... | C_m` is equivalent to the disjunction
of the closures of the `C_g`, so each split clause is a consequence of the
input, and so is each refutation clause. Their propositional
unsatisfiability is a refutation of the input. Activation only orders the
search; no inference depends on the model.

**Completeness.** The guard theory only grows, and each refutation clause
excludes the model it was found in, so a model abandoned for a refutation
never returns. Every split clause holds in the model, so every original
under a true assumption set has an active component, and within one model
the loop is the fair given-clause saturation. Either some model's branch
saturates or the theory becomes unsatisfiable. A saturation under AVATAR
may claim `Satisfiable` or `CounterSatisfiable` once
`cnf_saturation_complete` ([saturation.md](saturation.md)) verifies every
invariant on the final guard model: no unknown CDCL solve, every TRUE
guard owns a component clause, every recorded split and refutation clause
is satisfied by the model, no live parked clause is active under the
model, and every live active clause has been processed. A clause parked
by another clause's conditional simplification (subsumed, rewritten or cut
by a clause whose assumptions it lacks; `cnf_park_by` records that clause)
is exempt from the last two when that clause is in the final saturated
set (live, activated, not parked, its assumptions true), is itself exempt
so, or was retired as redundant by clauses that are (`cnf_parked_redundant`,
`cnf_final_covered`): it is redundant in the final branch. A retirement
records the clauses it is redundant by (`cnf_retired_by`: the subsumer, or
the simplifier and the simplified clause, under a subset of its
assumptions) at backward subsumption, demodulation and subsumption
resolution and at the given clause's forward demodulation and
subsumption resolution; a clause retired elsewhere is not followed. Under
`THVM_FOL_VGEN` the clause that parks the hypothesis of
`tests/atp/data/saturation/avatar_parked.p` is rewritten away later, and
the claim holds through the rewriting unit and the rewritten clause.
The activation matters: a derived unit that matches an existing component
is handed to that component by the AVATAR link and never activated, and
when the unit subsumed the component in the same step, neither does
inferences. SWV501-1.040 and SWV505-1.030 (unsatisfiable) reach such a
state; exempting by the assumptions alone claimed them satisfiable. With
the exemption the array problems SWV504, SWV507, SWV549, SWV550 and their
kin, which saturate in milliseconds, are claimed.

## The guard layer

**Assumption sets** (`CnfAsets` in `src/thvm.h`) are sorted lists of guard
numbers interned in one pool: a clause stores a set id, and id 0 is the
empty set, so a run without AVATAR compares one integer. Union goes
through a direct-mapped memo (4096 entries) because one given clause meets
many partners under the same sets; subset is a merge over the two lists;
whether a set is active is cached per set under the model's epoch counter.
There is no limit on the number of guards, nor on the size of a set.

**The component index** is an open-addressing table from a hash of the
component to its guard. The hash ignores the order of the literals and the
names of the variables, and a candidate is confirmed with `fol_clause_eq`
against the live clause that holds the component. A component whose clause
was deleted is not found and takes a fresh guard: under `--proof` the
engine keeps deleted clauses for the proof, and matching them would let
`--proof` change the search (test `fol/avatar-guard-memo-live-only`). Split
events are kept in a hash table over their `(A, components)` pair, so a
split that only re-meets named components and an already recorded event
adds nothing.

**The solver** is one incremental instance of the CDCL (conflict-driven
clause learning) solver of `src/cdcl/` ([finite_models.md](finite_models.md)
describes it), guard `g` as variable `g`. Split and refutation clauses are
added as they arise and the instance is solved again, keeping its learnt
clauses, activities and saved phases. A fresh guard's saved phase is the
value the split gave it, so a solve keeps the current selection wherever
the theory allows. A solve has no conflict budget; only the run's wall
deadline stops it (through the solver's poll), and then the all-true model
stands, which keeps every clause active. The refutation clauses stay an
antichain: an empty clause under a superset of a refuted set adds nothing,
and a smaller refuted set retires its supersets.

The layer it replaced (AVATAR-lite) kept a 256-bit guard mask per clause,
decided the guard theory with a node-budgeted DPLL run from scratch on
every refutation, and made every fresh guard true, so each split kept all
its components active. Past 256 guards a splittable clause was stored
whole. On the TypeTheory problems only Vampire proves, nearly every
undecided AVATAR attempt on TFA input reached that cap, and most `sup`
attempts on TFF input (see the measurement below).
Lifting the cap with every component active flooded the search: on
GEO063-3 the `sup-av` attempt split 25357 times into 12076 guards and no
longer found the refutation it found in 1.1 s with the cap. Selecting one
branch per split restores it.

## Proofs

Under `--proof` an AVATAR refutation prints as TSTP in Vampire's record
shapes (`prepass_emit_avatar`, `tools/atp_cli/fof_split.c`):

- `avatar_definition`: `spl<g> <=> ! [X..] : (C_g)`, an introduced
  definition of a new symbol, printed once per guard the proof cites;
- `avatar_component_clause`: `C_g | ~spl<g>` from the definition;
- the inferences under assumptions, each clause with its guards as
  negative 0-ary literals;
- `avatar_contradiction_clause`: `~spl<g1> | ... | ~spl<gk>` from an empty
  clause under `{a_g1 .. a_gk}`;
- `avatar_split_clause`: the split clause, from the split original and the
  definitions of its components;
- `avatar_sat_refutation`: `$false` from split and refutation clauses.

The last record cites an unsatisfiable subset of the split and refutation
clauses, not all of them. The emitter loads each record `c` into a fresh
CDCL instance as `c | ~s_c` with a selector variable `s_c`, solves under
every selector, and takes the failed assumptions of the final conflict
(`final[]` in `src/cdcl/solve.c`, MiniSat's `analyzeFinal`) as a first
core; deletion then drops each record whose removal leaves the rest
unsatisfiable, while the solves fit two million conflicts.

CheckProof (`tools/proof_check.c`, [casc_strategy.md](casc_strategy.md))
verifies each record on its own and abstains when it cannot:

- the SAT refutation and any other step over 0-ary and ground atoms are
  decided propositionally, by the same CDCL solver (twenty million
  conflicts): unsatisfiable parents and negated conclusion make the step
  valid, a model makes it invalid only when no ground atom was abstracted;
- a guarded inference is checked with the guard literals stripped, when
  every guard of every parent reappears in the conclusion;
- a definition is confirmed when it declares one new symbol and its body
  uses only problem symbols or symbols that another step declares (an
  introduced definition, or a Skolem constant of the clausification) whose
  whole derivation never mentions the defined symbol, so the definition is
  conservative. AVATAR names components of the negated conjecture over its
  Skolem constants (SEU026+1: `sP3 <=> ~p(sK4)`); before this rule the
  checker accepted only symbols declared by earlier introduced records and
  abstained on those definitions.

## Measurement

All runs are on one core per problem (`THVM_ATP_SCHED_MAX_PAR=1`), main
(58db161d) and this layer side by side on one 32-core machine, 16 problems
at a time each.

**Where the old layer fell short.** The TypeTheory gap list holds the 235
problems of the TypeTheory export that Vampire 5.0.1 proves at 60 s and an
earlier FindProof did not: 48 tfa oracle, 70 tfa realistic, 22 tff oracle
and 95 tff realistic. Vampire's proofs of them use AVATAR in 42, 60, 14 and
21; its TFA proofs close with `avatar_smt_refutation` (the guard theory with
arithmetic, decided by Z3), its TFF proofs with `avatar_sat_refutation`.
Main's AVATAR lanes alone at 30 s on the list:

| set | `fof-avatar` proved | `sup` proved | undecided AVATAR attempts at the 256-guard cap |
| --- | --- | --- | --- |
| tfa oracle (48) | 34 | 4 | `fof-avatar` 13/14, `sup` 109/113 |
| tfa realistic (70) | 50 | 3 | `fof-avatar` 20/20, `sup` 182/182 |
| tff oracle (22) | 1 | 2 | `fof-avatar` 1/9, `sup` 23/42 |
| tff realistic (95) | 14 | 13 | `fof-avatar` 7/83, `sup` 152/216 |

The node-budgeted DPLL never ran out of budget, and only 2 to 4 proofs per
set went through a refutation that used AVATAR; the others came from the
equational lanes the pre-pass hands off to. Main's whole schedule at 60 s
proves 151 of the 235. Of the 84 it misses, Vampire's proofs use AVATAR in
45: 17 TFA proofs (16 closed by `avatar_smt_refutation`) and 28 TFF proofs
(all `avatar_sat_refutation`).

**On those 84**, the `sup` and `fof-avatar` lanes alone at 30 s prove 4 with
this layer and none with main's: differenceInverseShiftLeft (tfa realistic),
rationalBoundOfScaled (tff oracle), integerZeroOfSigns and productZero (tff
realistic). Each proof is an AVATAR refutation (one to five split records
and an `avatar_sat_refutation`), and CheckProof confirms every AVATAR step;
it leaves the leaves and the definitions over the typed problem's symbols
unconfirmed, since it does not read TFF or TFA files.

**The whole schedule** (`--schedule --szs --proof`, 60 s on TypeTheory and
120 s on the CASC FOF and CNF problems of the baseline sample), every proof
checked by CheckProof:

| set | problems | main | this layer |
| --- | --- | --- | --- |
| CASC CNF | 30 | 21 (10 VerifiedGood) | 21 (10 VerifiedGood) |
| CASC FOF | 30 | 14 (5 VerifiedGood) | 14 (5 VerifiedGood) |
| tfa oracle | 284 | 173 | 172 |
| tfa realistic | 284 | 175 | 176 |
| tff oracle | 284 | 103 | 104 |
| tff realistic | 284 | 118 | 121 |

No proof checks VerifiedBad; the rest are Unknown (every TypeTheory proof,
for the reason above). The layer gains the four AVATAR proofs above and
rationalAdditionRespectsRight (`twee-raw` at 42 s, which main proved in two
of its three runs on the machine), and loses remainderIdempotent, which
`tgt-sel` proves at 26 s at the end of its 2 s slot: both builds prove it
in 16 of 16 runs under a uniform load on the same machine. Two more main
runs beside an earlier build of the layer gave 173 and 173, 173 and 175,
102 and 105, 117 and 118 on the four TypeTheory sets, the spread of the
measurement.

## Arithmetic of ground units

With arithmetic registered (TFA problems, [typed_first_order.md](typed_first_order.md)
item 6), every activated ground unit that is an arithmetic comparison or
equation, or an equation between two terms, is checked against the other
active ones (`cnf_arith_theory` in `src/fol/sat.c`, `fol_arith_refute` in
`src/fol/arith.c`). The literals are read as linear rows over their
non-arithmetic subterms, products of them included, and refuted by
Gaussian elimination of the equations and Fourier-Motzkin elimination of
the inequalities, with the integer tightening of `$int` rows. When that
leaves them consistent, each equation `P = 0` is also multiplied by the
monomials `m` that turn one of its monomials into a product the rows
already hold, as the row `P * m = 0`: `x = t` meets `x * y` as `t * y`,
which is how a definition reaches a nonlinear term (at most 32 such rows).
A refuted core `L1, ..., Lk` gives the clause `~L1 | ... | ~Lk`, an
`arithmetic_tautology` step citing `theory(arithmetic)`, which resolves
with the units down to the empty clause under the union of their
assumptions: a refutation of the branch, like any other. Under the plain
calculus the same empty clause ends the proof.

## Tests

- `tests/atp/test_fol.c`: `fol/avatar-sat-guard-both-sides` (a split whose
  component is its own guard, `~a | b | a`, forces nothing),
  `fol/avatar-guard-memo-live-only` (the index matches live clauses only),
  `fol/avatar-split-selects-one-branch` (a split selects the component of
  its earliest literal, or none when a named component is already true,
  and a refutation moves the model to the other branch),
  `fol/avatar-many-components` (602 guards, more than the 256 the bitset
  layer had, refuted through the guard theory),
  `fol/avatar-incremental-solver` (24 irrelevant splits around a core with
  no initial unit, which the node-budgeted DPLL gave up on after 2^24
  chronological backtracks), `fol/avatar-split-under-assumptions` (a
  clause derived under `{a}` splits into `~a | d | e`),
  `fol/arith-ground-refute` and `fol/arith-theory-check` (the arithmetic
  of ground units, plain and under AVATAR), and the earlier AVATAR tests of
  the file.
- `tests/atp/test_atp_avatar.c`: the `sup-av` attempt with `--proof` on the
  problems of `tests/atp/data/avatar/` (many components, the incremental
  theory, a split over a Skolem constant), each proof fed to CheckProof's
  strict profile, which must answer VerifiedGood. Main gives up on
  `incremental.p`, and main's CheckProof abstains on the definitions of
  `skolem_split.p`.
- `tests/atp/test_cdcl.c`: the solver, including solves under assumptions.

## Not covered

- **AVATAR modulo theories, in full.** Vampire closes most of its TFA
  proofs with `avatar_smt_refutation`: the guard theory together with the
  arithmetic of the ground components, decided by Z3 (Reger, Suda and
  Voronkov, "AVATAR Modulo Theories", GCAI 2016). The engine's theory check
  (Arithmetic of ground units, above) refutes the active ground arithmetic
  units by linear arithmetic, so the components `c < 3` and `5 < c` exclude
  each other once both are active; the SAT solver itself still sees only
  guards, so it may pick a model that arithmetic rejects and learn the
  conflict one refutation at a time, and nonlinear arithmetic is opaque
  beyond the products of equations.
- **The schedule.** The AVATAR lanes keep their slots and walls from the
  fit made with the old layer; a refit over every lane is the remedy for
  attempts that now finish sooner or later than their slot assumes.
- **Saturation claims** under AVATAR (see Completeness above).
- **Typed proofs.** CheckProof does not read TFF or TFA problem files, so
  every TypeTheory proof, AVATAR or not, checks Unknown at its leaves.
