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
model, and every live active clause has been processed. The split that
only says "a ground atom or its complement" is not asked for: the minimized
model leaves both out when no clause needs either, and it holds in every
model (`cnf_split_trivial`). A clause parked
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
subsumption resolution; a clause retired elsewhere is not followed. A
clause without such a record, as one that split or was simplified on its
own, is exempt when the final set reduces it: rewritten by that set it is a
tautology or subsumed by one of its clauses (`cnf_final_reduces`). Under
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

The Vampire-style AVATAR lane applies a satisfiable assignment in
guard order when deletion and given-clause tracing are off. Each
bound guard reads its signed level from the SAT model. An unassigned
variable selects neither polarity, and unbound guards keep their
values. Only a change to the current guard model advances the epoch
and revisits parked clauses in order. With deletion enabled, the
solver retains both models until it has checked for deactivations.
Given-clause tracing reports additions and removals in SAT level order.

A lane that brings clauses back in Vampire's order (`vav_queue=1`) works
from the change alone: the solver names the variables whose value moved
(`vsat_changes`), and each assumption lists the clauses parked for want of
it, or held back by a clause under it (`cnf_vg_hold` in `src/fol/vgen.c`).
A new model looks only at the lists of the assumptions that moved.

An in-process lane can set `cdcl_chrono=1` for the guard solver. With
this option a learned-clause jump over more than 100 levels above the
assumptions undoes only the last decision level. The asserting literal
takes the level required by its reason. `THVM_TPTP_TRACE` reports the
number of such backtracks for the enabled guard solver. The ordinary
guard solver uses nonchronological backjumping.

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
core. If the fresh solver used only propagation, the first core is
already minimal. Every record except the one with the failed selector
forced a distinct guard. Assign each of those records its forced guard.
Removing the last record leaves each survivor a separate guard it can
set to satisfy its own literal. For any other deletion, follow a path
from the removed record to the last one in the implication graph.
Give each next record on this path the preceding record's guard.
The guards are again distinct, so the survivors have a model.
A shared premise can feed several branches. Only one path needs to shift.

After decisions or learning, the implication graph alone no longer
gives this guarantee. The emitter tries to construct the matching
directly from the failed records. Each time a record has one remaining
guard, pair them and remove the guard from every record. Require each
used guard to occur at least twice and exactly one record to remain
unmatched. Every paired guard then has another occurrence in a later
record, so following these edges reaches the unmatched record and the
same path argument applies. The test only runs after the solver has
established the contradiction. A stalled matching, timeout or allocation
failure leaves the existing bounded minimization in control.

All further tests use subsets of the first core. Setting the remaining selectors
false satisfies the discarded records. Guards absent from the
core can then be fixed at level zero too. This avoids deciding them
again for every trial deletion. A failed setup retains the first core.
Deletion drops each record whose removal leaves the rest unsatisfiable
within two million conflicts and at most two seconds, capped at half
the remaining lane time.

CheckProof (`tools/proof_check.c`, [casc_strategy.md](casc_strategy.md))
verifies each record on its own and abstains when it cannot:

- the SAT refutation and any other step over 0-ary and ground atoms are
  decided by the same CDCL solver with a limit of twenty million conflicts
  and the [ground atom index](epr.md#answers-and-proofs). Inconsistency
  of the parents and negated conclusion validates the step. A satisfying
  assignment makes it invalid only when no ground atom was abstracted.
  For an untyped final `avatar_sat_refutation` with more than 1,024
  parents, strict replay reads up to 8,192 citations directly from the
  proof graph. Each one must be an earlier split or contradiction clause
  over Boolean names. The solver receives only those clauses. It must
  establish a conflict, and every parent still has to pass its own
  proof check. Other first-order inferences keep the 1,024-parent limit.
  See `tests/atp/native_large_avatar.sh`.
- a guarded inference can strip its guards when every guard of every
  parent reappears in the conclusion. For wide unit resolution the
  checker looks for a complementary pivot that matches the entire unit
  up to variable renaming. Removing that pivot leaves all variables of
  the other literals free. One renaming must then account for the whole
  residue, allowing the remaining literals to appear in any order.
- component clauses and splits are replayed from the definitions and, for
  splits, the original guarded clause. The checker gives each universal
  component distinct variables and compares the reconstructed clause
  with the source up to variable renaming and literal order. Each
  equation or disequality can reverse its sides independently, keeping
  its sign. If a later literal disagrees, the checker can try the other
  direction with the same earlier bindings. Distinct components must
  still use disjoint variables. If two independent single literals
  differ only by a variable renaming, the split may use one name for
  both. For example, `p(X) | p(Y) | q(Z)` needs only one copy of the
  universal clause `p(X)`. In `p(X) | p(Y) | q(Y)` the second copy
  shares a variable with another literal and cannot be dropped by
  this check. The renaming check handles up to 256
  literals with a shared budget of 65,536 matching and traversal steps.
  Ordinary clausification keeps its directed comparison. See
  `tests/atp/test_atp_avatar.c`.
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

A lane with `avatar=1,smt=1` also checks ground arithmetic before
selecting a given clause. The check considers units whose assumptions
are true in the current guard model, including units still in the
passive queue. It tries up to 16 newly available units per pick,
newest first, as starting points for the existing arithmetic refuter.
A refuted core contributes the same arithmetic tautology and branch
refutation as the activation-time check. `THVM_FOL_TRACE_GIVEN=1`
prints the model conflict's lemma and premise IDs and marks passive
premises.
The strategy decoder maps Vampire's `sas=z3` to this opt-in option
for the native solver.

When `vavatar=1` is also selected, the arithmetic solver requests
Boolean names for ground units, including those derived under a parent
assumption. The resulting implication connects the old assumptions to
the new name. With complementary components enabled, the opposite
literal can participate in another branch. This leaves congruence
closure under its independent `acc` setting. An inlined singleton split
must repeat exactly the signed unit in its checked premise.
See `tests/atp/atp_inproc_smt_units.sh` for both polarities.

For two complementary ground units, the typed checker verifies both
definitions and the cited component before accepting the disjunction
of their positive names. For a component defined by a universally
quantified two-literal clause, the name implies that clause for each
value of the variable. The converse would need a witness. A split can
extract one such component if every other disjunct is ground. Replay
expands it under the parent's binder and checks the full clause.
The NUM860_1 regression in `tests/atp/native_tff_num860.sh` also
checks the final Boolean refutation against only the cited clauses.

On integer-only lanes with `avatar=1,smt=1`, `smt_fixed=1` also checks
nonlinear disequalities when linear elimination finds no contradiction.
For each factor it looks for lower and upper bounds with unit
coefficients that force the same integer. Strict comparisons shift the
bound by one. If every factor is fixed and the polynomial difference
evaluates to zero, the conflict cites the disequality and the two
bounding units for each distinct factor. Missing bounds and arithmetic
overflow leave the disequality open. This option is off by default.

On the same integer-only lanes, `smt_product=1` checks two signed
product contradictions after the existing arithmetic tests. It can
refute a strictly negative product of two nonnegative factors. It can
also use `y >= 0`, `m >= y` and `q + y >= 2*m` to derive `y*q >= y*y`,
which contradicts `y*y > x >= y*q`. The sum and square may each have
one name defined by a cited equality. The check uses the original
rows in the bounded arithmetic system. Only selected ground units
participate. The option is off by default.

The proof contains the complements of those units in an
`arithmetic_tautology` clause. The checker verifies the sign premises
and expands the cited equalities. In the second case it checks that
`y*(2*(m-y) + (q+y-2*m)) + (y*y-x) + (x-y*q)` is identically zero
although its middle summand must be positive and the others
nonnegative. `tests/atp/atp_inproc_smt_product.sh` exercises both
contradictions from the SWW609_2 proof and the named variant.

The full SWW609_2 regression in `tests/atp/native_tff_sww609.sh` binds
an erased first-order proof to the typed input. Replay checks each
ground definition against the signature available before its fresh
constant was introduced. A fold must use every cited definition in
order and produce the claimed clause. In addition to the product
identity, replay checks sums of up to seven complemented bounds with
positive weights and at most one signed equation. At least one bound
must be strict and the resulting polynomial must vanish.

Two complementary unit names require both definitions and a checked
component of one of them. The closing step uses only the cited split
and contradiction clauses. Within the small conflict limits, up to 12
names use exhaustive enumeration. For 13 through 128 names and at most 128
clauses, unit propagation runs to a fixed point. If clauses remain
open, replay assigns an open name both ways. Both branches must
close within a shared budget of 4096 nodes. The SWW642_2 factorial
proof needs one such split. Omitting either the product conflict or
the integer gap conflict leaves a satisfiable set of cited clauses.
SEV424_1 with `anc=3` cites 91 clauses over 90 names. Its regression
in `tests/atp/atp_inproc_sev425.sh` removes or replaces citations
that involve names in the high half of the 128-bit masks.

For erased typed proofs with more than 128 split names in the proof
or more than 128 closing clauses, replay builds a separate Boolean
problem from the cited clauses. Every literal must be a signed,
authenticated component name. The checker accepts only an unsatisfiable
result from conflict-driven clause learning (CDCL) within 4096
conflicts. An exact erased `avatar_sat_refutation` can cite up to
8192 clauses directly by index. The ordinary parent formula arrays
retain their 1024-entry limit. A satisfiable set,
an allocation failure or an inconclusive search leaves the proof
unverified.

HWV087_2 uses 869 closing clauses over 648 names. Removing the first
citation leaves a satisfiable set of 868 clauses. See
`tests/atp/native_tff_hwv087.sh` for the saved proof, altered
certificates and the record limit. The isolated search and replay
are in `tests/atp/atp_inproc_hwv087.sh`.

HWV051_6 has a certificate with 6804 closing clauses over 6803 names.
The checker uses the formula occurrence index to verify that each
split name occurs only as a nullary predicate. Introduction annotations
are checked separately since a declaration can name a symbol absent
from its own formula. The original source, naming chain, arithmetic
and final citations have separate controls in
`tests/atp/atp_inproc_hwv051.sh`.

On integer-only lanes with `avatar=1,smt=1`, the additional opt-in
setting `smt_pred=1` connects opposite predicate units to arithmetic.
If `P(c)` and `~P(t)` hold in the current branch, then `c != t`.
Predicates of higher arity must agree in all but one argument.
The check considers up to 256 ground predicate units and tries up
to 16 pairs when the available units change. It submits a tentative
disequality to the integer solver. If a refutation uses it, the proof
records a congruence lemma citing equality theory and two resolutions
that carry the assumptions of both predicates.

With `smt_fun=1` on an integer-only `avatar=1,smt=1` lane, two
ground applications of the same uninterpreted function can supply a
disequality to arithmetic. For example, `f(c,a) = x`, `y = f(c,b)`
and `x != y` imply `a != b`. All other arguments must match exactly.
The three units must be selected by the current model. A check tries
at most 4096 pairs and submits up to 16 disequalities. It records
the equality lemma and three resolutions only if the arithmetic
conflict uses the new disequality. The option is off by default.

`tests/atp/atp_inproc_smt_fun.sh` isolates the even-exponent case of
SWW633_2. The quotient equation `n = 2*q + r` and `r = 0` imply
`n = q + q`. Distinct results for the two powers contradict this.
Strict replay checks the function head, common arguments, both
results and the changed argument. It also checks the polynomial
argument of the original power equation and uses both arithmetic
premises with coefficients of magnitude one.

With `smt_fun=2`, if the 255 most recent active model units fill the
window without producing a conflict, the solver tries a second window
of the same size. Up to 128 of the oldest eligible units outside the
first window replace its least recent units. Both windows have the
same pair and attempt limits. If shrinking a conflict removes the
tentative disequality, this mode keeps the conflict using only its
actual premises. It emits no congruence lemma in that case.

`tests/atp/atp_inproc_sww633.sh` exercises both branches of fast
exponentiation. The second window brings the power equation and
remainder bounds back into scope. For the odd case, `0 < r < 2` pins
the integer remainder to one. The checker verifies that the two
complemented bounds are opposite polynomials and that the difference
between the proposed exponent and `n = 2*q + r` equals one of them.
Other linear conflicts can use one doubled bound if the sum of all
the nonnegative rows and the signed equation is a negative constant.

Replay checks each function congruence against the original argument
trees. It evaluates closed integer sums, products and negations,
removes neutral factors and summands, and checks false comparisons
before dropping them. A ground split with one equality may reverse
its sides if all component definitions and guards still match.
The final conflict uses 54 cited clauses over 51 names.

On a mixed monomorphic signature, `smt_fun=3` tries the recent window
with a restricted arithmetic check. It uses the two function
applications only for congruence. Their differing arguments and all
arithmetic rows must use integer numerals, declared integer constants
or sums of these up to depth four. The arithmetic core maps back to
the original unit indices, including the tentative disequality at
index zero. A missing declaration, a noninteger sort or an untyped
generated symbol cannot provide an integer constant. On integer-only
lanes this mode behaves like mode 1.

`tests/atp/atp_inproc_smt_index.sh` isolates seven premises from
SWW676_1. Given `a[i] = x`, `a[m] = y`, `x = e` and `y != e`,
demodulation yields `y != x` and congruence gives `m != i`.
The other three premises give `m <= i < t` and `t = m + 1`.
Replay checks the three integer declarations and the exact endpoints
before concluding `m = i`. The control with `t = m + 2` admits
`i = m + 1`, so different values at those indices are consistent.

With `smt_fun=4`, the mixed check can also use up to 64 generated
integer constants per lane. A nullary Skolem symbol must occur directly
in a registered integer comparison in the input clauses before Vampire
preprocessing. A ground definition introduced by the Twee goal transformation
must name a checked sum or a declared `$int > $int` application to an
integer argument. Definitions are processed inside out. The table
belongs to one search because a later lane can reuse the same label
for a different term. Derived comparisons and arbitrary equations
cannot add names.

Replay rebuilds this evidence from the checked Skolem substitution and
fresh ground definitions. It accepts either orientation of the successor
equation. The same test exercises `smt-witness.p` with a quantified
index and `smt-definitions.p` with both an array witness and an index.
The latter names `mid(b)` and its successor. Substituting the array for
the index or passing it to `mid` invalidates the arithmetic lemma.

With `smt_fun=5`, an equation `F(i) = x` and a disequality
`F(k) != x` can supply `i != k` directly. The search follows a
single differing argument through at most eight matching uninterpreted
applications. All other arguments must agree at each level. It uses
the same bounded candidate window and integer checks as mode 4.
The proof keeps the explicit AVATAR components so both resolutions
of the equality lemma cite their premises. Strict replay checks the
ground lemma by congruence closure on its complements, then checks
the arithmetic lemma and the final Boolean contradiction separately.
For a three-literal equality conflict in an erased typed proof,
the single positive equality may occur in any position. For example,
in SEV424_1 the equalities `cardinality(S) = 1` and `n = 1 + x` imply
`n = cardinality(S) + x`. The checker requires ground terms, the
equality theory source and a contradiction from all complements.
Reflexivity, symmetry and transitivity may have variables
(`pc_tff_equality_axiom`): an equality proxy's axioms are such steps.

`tests/atp/atp_inproc_smt_nested.sh` isolates the ground conflict
from SWW597_2. The two reads `tb2t2(get(a,t2tb(i)))` and
`tb2t2(get(a,t2tb(k)))` disagree on whether their result is white.
The bounds `i <= k < j` and `j = i + 1` force `i = k`. Widening
the interval or using a different array removes the contradiction.

Mode 5 also records the arity of each fresh Skolem function used
directly as an integer comparison operand in the input clauses.
Only a ground application of the same symbol and arity can then serve
as an integer index. Its arguments can have other sorts. Strict replay
reconstructs the result sort after checking the original quantifiers,
the lexical arguments in the Skolem substitution and symbol freshness.
In `tests/atp/atp_inproc_smt_nested_witness.sh`, the interval witness
depends on the array. `sk0(a)` can serve as an index, while `a` alone
cannot.

The upper endpoint can instead be a fresh constant introduced in
an equation `J = I + 1` in the original clausification. Mode 5 accepts
either orientation of this ground integer successor equation. Replay
checks the same evidence in the Skolem substitution before checking
the gap lemma. The lemma must still cite the correct endpoints and
the offset must be exactly one. The second fixture in the same test
covers a witness that depends on this fresh endpoint.

With `smt_fun=6`, a complete table of ground equations can refute
a bad read at an unknown integer index. For `2 <= N <= 16`, the
model must give `0 <= i < N` and one equation `F(k) = v` for every
integer `k` in that interval. If all values lie in the interval,
neither `F(i) < 0` nor `N <= F(i)` can hold. If the values are
also distinct, `F(i) = F(j)` and `i != j` contradict the same
pair of bounds for each index.

The read has a declared unary outer function returning an integer.
Its index can occur once, up to eight applications deep, with every
other argument fixed. The model check tries the recent 255 units,
then up to 128 early units with the most recent units filling the
remaining slots. Both windows retain only active ground facts.
Mode 6 also runs the mode 5 nested read check.

The proof gives the complements of the guards, the disputed read
and all table equations in index order as an arithmetic tautology.
Resolution discharges each literal against a cited unit. Strict
replay substitutes each numeral into the whole read and checks
the range and any required distinctness. In SWW666_2 the range
witness comes from one implication of the original equivalence.
The checker matches the implication under its original universal
prefix before validating the Skolem arguments. See
`tests/atp/atp_inproc_smt_table.sh` and `tests/atp/atp_inproc_sww666.sh`.

With `smt_fun=7`, opposite non-strict integer bounds can establish
equal indices for a sequence of named reads. Mode 7 checks up to
three pairs of applications in the 255 most recent active ground
units, with a budget of 65536 candidate pairs per window. Each pair
must have the same head and agree in every argument except the two
values established equal at the preceding level. At the end the
results must be explicitly distinct, possibly through one additional
equality. The mode also runs the mode 5 check.

In `tests/atp/data/tfa/smt-chain.p`, the bounds force `i = 0`.
Packing the indices, reading the same array and unpacking the two
results should therefore give the same integer. But one result
equals zero and the other differs from zero. The proof resolves
the result disequality backwards through each pair of equations.
The resulting index disequality contradicts the two bounds by
trichotomy. Each resolution carries its component assumptions into
the final AVATAR conflict. `tests/atp/atp_inproc_smt_chain.sh` checks
the proof and removes each premise in turn.

Mode `smt_fun=8` also handles two integer results `x` and `y` when
`x = z + 1` and `y <= z`. The proof first resolves an arithmetic
tautology with both units to obtain `x != y`. It then follows the
same congruence and trichotomy steps as mode 7. A ground definition
of a unary function declared to return an integer can supply an
integer name even when its argument has a different sort.

When the recent window fills, mode 8 examines up to 1024 indexed
entries for 255 distinct active ground facts. It keeps the newest
available citation for each signed fact, counting a reversed equality
as the same fact. This keeps older applications visible when several
components repeat a unit. In `tests/atp/atp_inproc_sww631.sh`, the
proof needs three pairs of named applications, the successor and
the upper bound together in one model. Strict replay checks each
step and the final conflict against the original SWW631_2 input.

The full SWW676_1 binary search proof uses `select=14` and
`smt_fun=4`. Prioritizing the negative array equality lets the
prover substitute the witness index into the left search interval.
The resulting upper bound and the bound from the other interval
are both needed. Removing either associated conflict leaves the
Boolean premises satisfiable. See `tests/atp/atp_inproc_sww676.sh`.

For this erased proof the checker takes the sortedness implication
from the original universally quantified equivalence. It checks each
Skolem tuple separately, including the extensionality witness over
two arrays and the constants from the negated conjecture. The tuples
share a limit of 32 fresh names. A definition may replace a ground
subterm inside an open clause. The remaining variables must match
under one bijection across the entire clause.

To check a midpoint bound, replay complements each literal and
subtracts one for each strict integer inequality. It tries weights
one and two for up to six linear rows over at most seven atoms.
Only a complemented disequality can contribute a signed equation.
Every variable coefficient must cancel and the resulting constant
must be negative. Checked integer arithmetic rejects overflow.
An integer comparison in the matched Skolem formula establishes the
sort of a ground operand such as `length(A)` without assigning that
sort to the array.

In `tests/atp/data/tfa/smt-power.p`, the base and successor power
equations imply that `c` is even. The two bounds give
`c - 1 <= 2*d <= c`, so `mark(c)` entails `mark(2*d)`. The native
checker verifies the congruence lemma and independently checks the
integer gap by taking the greatest common divisor of the coefficients
of the difference, optionally after adding or subtracting a cited
equality. Only zero can be a multiple of that divisor between the two
checked bounds. When the writer inlines multiple splits, the checker
propagates their cited ground literals using structural atom identity.
See `tests/atp/atp_inproc_smt_pred.sh` for direct and combined proofs.

### Equality and arithmetic together: `smt=2`

The checks above look at a few shapes of conflict. With
`avatar=1,vavatar=1,smt=2` a model of the splits must instead have a model
in the theory, as under Vampire's `sas=z3`. After each satisfiable solve
the ground units that the model selects go to `fol_smt_check`
(`src/fol/smt.c`), and a refuted set becomes a conflict clause of the SAT
solver, which then looks for another model (`cnf_vav_smt` in
`src/fol/sat.c`). The solver joins three parts:

- congruence closure (`src/fol/scc.c`) for equations and predicates;
- a simplex tableau over exact rationals for comparisons and arithmetic
  equations (Dutertre and de Moura, CAV 2006), which rounds a bound on
  integers and splits an integer of fractional value. Once most
  rows belong to forms that the last call did not use, all rows leave the
  tableau, and each returns with the next use of its form;
- the terms they share. Equal terms of one class are equal in the tableau.
  When the tableau gives two terms one value and a congruence or a
  disequality needs to tell them apart, the search splits into `u < v`,
  `v < u` and `u = v`.

A product of two unknowns is one unknown to the tableau. Lemmas on signs
and bounds of its factors are added as the values call for them. Of two
products `u * y` and `v * y` in another order than `u` and `v`, with the
sign of `y` known, the search splits on the order of `u` and `v` and adds
the product of `u - v` and `y`.

A refutation is a tree of ground clauses: each is an instance of one theory
(`arithmetic_tautology` or a congruence) or a resolvent of two, and the
last one denies the units it used. These clauses are stored like any
others, so the proof prints them and the strict checker replays each one.

The answer 1 means that nothing was refuted. It is no model: products, the
limits at the top of `smt.c` and numbers past 90 bits leave cases open. No
saturated search on arithmetic input reports a model, with this check or
without ([typed_first_order.md](typed_first_order.md)). Terms, rows and values stay
between calls, while bounds and classes belong to one call. The classes are
undone before a new term is read, since a term that is only equal to
another one in the last model must not take its place in later ones
(`fol/smt-check-keeps-terms-apart-between-calls`).

`THVM_FOL_TRACE_GIVEN=1` prints a line `[TG] theory check:` per call.
`vstrat.py follow` asks for `smt=2` where the strategy has `sas=z3`. The
lanes of the schedules keep `smt=1`.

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
  of ground units, plain and under AVATAR), `fol/arith-smt-check` (a
  contradictory arithmetic split and a split with a consistent branch),
  the `fol/smt-check-*` tests (random ground literals against small
  models, one solver used for many calls against a fresh one, and every
  step of a refutation on its own), and the earlier AVATAR tests of the
  file.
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
  Voronkov, "AVATAR Modulo Theories", GCAI 2016). `smt=2` does the same
  with a solver of its own. It has no quantifiers, no arrays and no complete
  method for products, and it is in no scheduled lane yet. Z3 may pick
  another model, so the traces of the two provers part at the first choice.
- **The schedule.** The AVATAR lanes keep their slots and walls from the
  fit made with the old layer; a refit over every lane is the remedy for
  attempts that now finish sooner or later than their slot assumes.
- **Saturation claims** under AVATAR (see Completeness above).
- **General typed replay.** The native checker supports the bounded
  [typed first-order profiles](typed_first_order.md), including the
  erased AVATAR certificates above. Other typed inferences and
  unchecked theory claims still yield `Unknown`.
