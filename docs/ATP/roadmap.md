# Toward Vampire parity: the ATP track's plan

The goal is a prover that serves as a hammer for TypeTheory's Superfunctions:
a goal from TypeTheory's environment, translated to TPTP, proved by
`TFindProof` or `bin/FindProof`, and its proof rebuilt and checked by
TypeTheory's kernel. The way there is Vampire's: its techniques, one at a
time, across every TPTP category. CASC (the CADE ATP System Competition)
measures the same work from the competition's side.

## Where it stands

| TPTP category | thvm today | Vampire |
| --- | --- | --- |
| UEQ (unit equality) | unfailing completion, Waldmeister's trajectory step for step; CASC-J13 4th of 10 (269/400) | superposition; first at CASC-J13 (Vampire 5.0.1, 370/400) |
| CNF, FOF (first order) | clausification, then the `sup` lane (the clausal engine, `src/fol/sat.c`, in the superposition calculus with the Discount loop and AVATAR ([avatar.md](avatar.md)), as short attempts; [casc_strategy.md](casc_strategy.md) section 3.1) beside the lanes that encode the problem equationally (Horn clauses via ifeq) after a bounded clausal pre-pass; 91/400 at CASC-J13, 108/400 since, at 180 s | full superposition with literal selection, AVATAR, subsumption resolution, demodulation; first at CASC-J13 in FOF (381/400) |
| FNT, SAT (models) | a SAT-based finite model builder (MACE style, after Paradox: flattening, clause splitting, a CDCL solver growing across domain sizes, the least-number heuristic), every model checked against the original records; on one core at 120 s, 18 of 30 FNT and 24 of 30 SAT problems of the baseline sample ([finite_models.md](finite_models.md)); one-element models; saturations that certify a model: the clausal pre-pass under a complete configuration, the completion of the ifeq encoding of a Horn set ([saturation.md](saturation.md)): on the TPTP problems rated below 1, at 30 s on one core, CNF Satisfiable 217 -> 447 of 1144 and FOF CounterSatisfiable 150 -> 307 of 810 | the SAT-based finite model builder, multi-sorted; 20 and 23 of the same 30 |
| TF0 (typed, monomorphic) | the TPTP reader translates typed formulas and typed clauses to FOF, sound and complete by monotonicity (nonmonotonic sorts tagged), then the FOF pipeline runs; no sorts in unification or the orderings ([typed_first_order.md](typed_first_order.md)) | sorts in unification, ordering and clausification |
| TF1 (typed, polymorphic) | the reader translates to FOF with types as terms: type arguments kept, the variables monotonicity flags tagged by a binary `tag(Type, term)` (Blanchette, Boehme, Popescu and Smallbone); sound, no model is claimed; arithmetic uses ground evaluation and guarded numeric theory axioms ([typed_first_order.md](typed_first_order.md)); 20/30 of a TF1 sample at 120 s on one core (Vampire 26, E none), 13 of the 20 proofs verified by `--check` and 7 left unconfirmed at the Horn encoding's `equality_encoding` steps | polymorphic superposition |
| TFA, TXF (arithmetic) | TFA: the TF0 translation plus evaluation of ground arithmetic, theory normalization to polynomials, a decision procedure for conjectures that arithmetic decides given definitions and axiom instances (linear arithmetic over monomials with low-degree products and integer cuts; instances by matching modulo arithmetic, Skolemized existential axioms included), and a fixed set of theory axioms per arithmetic symbol used, after Vampire; sound, incomplete, never Satisfiable ([typed_first_order.md](typed_first_order.md)); 19/30 of a TFA sample at 120 s on one core (Vampire 27), and of TypeTheory's tfa export at 60 s on one core 180 oracle and 188 realistic problems of 284 (Vampire 179 and 187), none verified bad; TXF (FOOL, TX0): translated to TF0 first, formulas in term position split out of their atoms, models kept when no arithmetic sort occurs; 18/30 of a TXF sample at 120 s on one core before TX1 support (Vampire 25; 6 of the 30 are TX1) | evaluation, theory axioms, ALASCA, AVATAR modulo theories; FOOL by the same translation, formulas in term position named, and FOOL paramodulation |
| TX1 (polymorphic FOOL) | the TF1 reader preserves Boolean type arguments, names formulas in term position, and lifts typed conditionals and local definitions. Sort guards preserve the two-value Boolean domain ([typed_first_order.md](typed_first_order.md)). Before polymorphic arithmetic support, direct FindProof had 2 verified proofs on a 30-problem TPTP v10 sample at 15 s. Its one-core schedule solved 0, and Vampire 5.0.1 solved 11 including 3 with arithmetic. Ranking the original formulas before Boolean and sort expansion raised the explicit 32-premise MePo attempt from 1 to 5 verified proofs on the same sample | symbolic arithmetic reasoning within polymorphic input and native Boolean reasoning |
| THF (higher order) | TH1 type instances feed the TH0 applicative encoding in TF0 (definitions unfolded, lambda lifting, an application symbol per function type, extensionality; comprehension constants in one lane). The encoding is sound and incomplete. A separate search checks finite models of monomorphic THF on the original input ([higher_order.md](higher_order.md)). The original TH0 path solved 16/30 in the THF sample at 120 s on one core and 146/300 in the TH0 sample at 60 s. Vampire 5.0.1 with `--mode casc` solved 10 and 60 of those samples, E solved 0 of the 30. | combinator and lambda superposition |
| Induction | none | structural and integer induction |

On a size-stratified sample of 30 arithmetic TX1 problems from TPTP v10's
SWW family, the earlier reader rejected every input. With guarded
arithmetic, FindProof reported 4 theorems at 15 s per problem and its
clausal SInE attempt reported 0. CheckProof returned Unknown for all four
proofs. Keeping formula-position local definitions and conditionals in
the formula raised the counts to 9 and 8, with 8 distinct proofs accepted
across both attempts. Vampire 5.0.1 in single-core CASC mode solved 30.
Input equality resolution lets the clausal attempt prove the full
SWW680_1 problem with SInE tolerance 1, depth 2, and generality 0.
FindProof and the in-process THVMLink method cite the same two premises
as Vampire. CheckProof accepts the full and reduced proofs. On the same
30 problems, those SInE settings reported 10 theorems before input
equality resolution and 12 with it. CheckProof accepted 10 and 11,
respectively.

## Order of work

Ranked by what a hammer for TypeTheory needs first. TypeTheory's library is
typed and arithmetic (Integers, Rationals, NumberTheory) and full of
induction, and its export is TFF and TFA (typed first order, with
arithmetic).

1. **TF0 sorts**: TypeTheory's export cannot be read without them, and they
   are cheap. The reader translates TF0 to FOF by monotonicity
   ([typed_first_order.md](typed_first_order.md)); sorts in the clausifier,
   unification and the orderings remain, to cut the ill-sorted inferences
   the erased problem still allows.
2. **Full clausal superposition** as the engine for non-unit problems, not
   a pre-pass: a given-clause loop with literal selection, demodulation,
   subsumption and subsumption resolution, with TSTP proof output for every
   inference (TypeTheory re-proves each inference with its own tactics).
   The `sup` lane is the first part: the superposition calculus, the
   Discount loop, oriented demodulation and AVATAR, run as short attempts
   in the CNF/FOF schedule. Forward subsumption resolution is available
   as an optional simplification with a single complementary match.
   The limited-resource strategy tuned to the run and a faster inner
   loop remain.
3. **Arithmetic (TFA)**: evaluation of ground arithmetic, theory axioms,
   theory normalization, a decision procedure for the conjectures
   arithmetic decides, and in it matching modulo arithmetic, the instances
   Vampire's unification with abstraction and theory instantiation find
   (done: [typed_first_order.md](typed_first_order.md)). Unification with
   abstraction in the clausal search itself did not pay: over TypeTheory's
   tfa export at 60 s it gained 2 problems and lost 3 (theory instantiation
   on top gained 1 more), and on the TFA sample at 120 s it gained one
   problem, after 80 s; neither was kept. ALASCA-style linear arithmetic
   superposition and induction remain, which the rest of the TypeTheory
   gap needs (Euclid's lemma and the monotonicity of powers of two among
   the oracle problems; divisibility, remainder, evenness and facts about
   rational cones among the realistic ones, given 63 to 280 axioms); the
   theory phases of [unification_roadmap.md](unification_roadmap.md).
4. **Induction**: structural induction over term algebras and integer
   induction, as Vampire generates induction formulas from goals.
5. **AVATAR**: splitting with a SAT solver, over the clausal engine. In
   place ([avatar.md](avatar.md)): components named through an index, no
   limit on guards, the guard theory in an incremental CDCL solver,
   model-guided activation, and proofs CheckProof verifies
   propositionally. AVATAR modulo theories, arithmetic in the solver,
   remains; most of the TFA part of the TypeTheory gap needs it.
6. **Finite model building** with a SAT solver, for FNT and for refuting
   false conjectures before a long proof search. In place
   ([finite_models.md](finite_models.md)): the `fmb` lane, first in a
   concurrent schedule in a slot of a tenth of the wall and second in the
   one-core sequence;
   367 to 1371 of the library's 1953 Satisfiable and CounterSatisfiable
   problems rated below 1, at 30 s on one core. Sort inference, symmetry
   breaking beyond the constants and wide Skolem functions remain.
7. **THF beyond the current encoding, and TF1 beyond the translation.**
   Bounded TH1 type instantiation and choice feed the first-order encoding
   ([higher_order.md](higher_order.md)). Higher-order unification and wider
   TH1 coverage remain. For TF1: polymorphic
   unification in the engine, and a lighter encoding that leaves infinite
   types untagged.

Each method lands with tests, a description in [algorithms.md](algorithms.md)
(the mathematics) or [engineering.md](engineering.md) (the data structures),
or a page of its own listed in [README.md](README.md), its `THVM_ATP_*`
knobs in [env_knobs.md](env_knobs.md), and its benchmark result.

## Measuring

- **Benchmarks** run in sandboxes DevOps provides: the TPTP library,
  Vampire and E as baselines, stratified samples per category at fixed time
  limits, every claimed proof checked by `bin/FindProof --check`.
- **The hammer measure** is TypeTheory's export of about 240 library
  theorems (Integers, Rationals, NumberTheory) as TFF and TFA problems, in
  two variants: the theorems its hand proof cites (prover strength alone)
  and the whole environment before it (with premise selection). A theorem
  counts when its proof is found and TypeTheory's kernel accepts the rebuilt
  proof.
- **CASC**: the categories above, at the competition's time limits.
