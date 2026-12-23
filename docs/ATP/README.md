# ATP: automated theorem proving

`src/atp/` is thvm's equational theorem prover. Given equational axioms
and a goal equation, it searches for a proof by unfailing Knuth-Bendix
completion: it orients axioms into rewrite rules under a reduction
ordering, forms critical pairs (CPs) by superposition, normalizes them,
and checks whether the goal's two sides reach a common normal form. The
default trajectory follows Waldmeister step for step; mechanisms ported
from Twee, Vampire and Prover9, associative-commutative (AC) completion,
the condensed-detachment lanes, the first-order (FOF) clausal front end
and the learned selection layer are flags and schedule entries on top.

[Proof shortening](shortening.md) reuses verified derivations and searches
from both ends of a goal after completion has produced a certificate.

Two surfaces drive it:

* **`bin/FindProof`** (`tools/thvm_atp_cli.c` over `tools/atp_cli/`,
  `make bin/FindProof`): the CLI over TPTP input and the CASC (CADE ATP
  System Competition) entry. `bin/FindProof --check` is the proof checker
  (`tools/proof_check.c`), entered in ProoVer as CheckProof. For
  untyped proofs `THVM_PROOFCHECK_STRICT=1` checks the claimed consequence
  even if a different prover supplied its own inference name.
  `THVM_PROOFCHECK_STRICT=native` additionally requires a recognized
  inference name, unambiguous step names, and a final plain theorem step
  deriving false. An empty input clause can also end with
  `cnf_transformation` of status `esa` (equisatisfiable) if its single
  parent is a checked `nnf_transformation` theorem already equal to
  `$false`. See `tests/atp/native_empty_clause.sh`.
  Only a single-premise `negated_conjecture` inference
  with status `cth` may cite the original conjecture. Both profiles can
  prove a step by internal entailment. A recognized name alone cannot
  establish how the original prover derived the result. A refutation
  may depend on the conjecture only through a checked negation. A
  role change or a mixed status cannot justify that edge. When the
  checker cannot allocate a citation graph, the result is `Unknown`.
  See `tests/atp/native_rule_names.sh` and
  `tests/atp/test_atp_proof_structure.c`.
  Without the original typed problem, the legacy checker can recognize
  a literal negation of the normalized conjecture. The translation
  itself stays `Unknown` until the original is available for strict
  checking. See `tests/atp/check_erased_conjecture.sh`.
  For an untyped `file(path,name)` citation the checker compares the
  full formula label in the original problem, including any suffix
  beyond the 191-byte proof name buffer. Longer labels may be lower
  words or single-quoted atoms of up to 4,096 decoded bytes. An
  unsupported long label cannot supply a matching prefix. See
  `tests/atp/native_long_names.sh`.
  On untyped problems the checker keeps double-quoted distinct objects
  separate from ordinary constants and single-quoted atoms. A first-order
  axiom with source `introduced(theory,[distinctness_axiom],[])` may
  state that two different objects occurring in the problem are unequal.
  Each must be a constant. The checker verifies the escape sequences and
  both problem occurrences. Without a verified distinct interpretation
  a countermodel of the weaker theory is inconclusive. See
  [the replay and mutation checks](../../tests/atp/native_distinct_objects.sh).
  For an untyped universal matrix whose direct distribution would
  produce over 4096 clauses, the checker searches for the cited clause
  one disjunct at a time. It chooses one branch of each conjunction
  and requires both branches of a disjunction. All the literals must
  match under one variable renaming, including multiplicities. An
  exhausted search leaves this check inconclusive. The two-parent
  replay also simplifies explicit `$false` disjuncts in split proofs.
  For clauses with new definitions it performs this simplification
  after assigning names, so auxiliary definitions keep their original
  order. A clause of the reconstructed normal form can contain up to
  256 literals. A wide `cnf_transformation` declaration must name
  every predicate first introduced in that clause exactly once.
  A verdict for a group of definitions can be reused only while
  checking the same proof. See `tests/atp/native_distributed_clause.sh`,
  `tests/atp/native_definition_constants.sh` and the repeated-parse
  test in `tests/atp/test_atp_proof_leaves.c`.
  A single-parent untyped `skolemisation` step can declare up to
  512 fresh witness functions. Above 16 symbols, the checker accepts
  only an exact reconstruction from the quantified parent. It checks
  the complete list, variable dependencies and symbol freshness.
  The semantic fallback keeps its 16-symbol limit. See
  `tests/atp/native_fof_witnesses.sh`.
  Both strict profiles can verify a reduction of one untyped clause.
  Variables in the conclusion stay fixed. Equality resolution unifies
  both sides of a negative equality, including variables inside functions.
  Factoring can merge several occurrences and reorder literals, provided
  one substitution covers the entire conclusion. When a single step
  deletes several disequalities, the checker unifies all the deleted
  sides before matching the remaining literals in order. This search
  tries up to 2,048 alignments and partial alignments. Binary equality
  factoring retains the disequality between the two remaining sides.
  For example, `u = v | u = w` implies `u = v | v != w`. A failed match
  leaves the step to the ordinary entailment check with its usual limits.
  See `tests/atp/native_unary_equality.sh`.
  For unit equations and disequations, the checker tries clausal
  superposition before searching for a completion proof. This includes
  rewriting disjoint sites with different instances of a single cited
  equation. Both sides of the target share one substitution. The checker
  also requires each parent guard in the conclusion. See
  `tests/atp/native_parallel_demod.sh`. When a step
  cites additional ground equations naming terms, the checker contracts
  those terms to their names in citation order in the first two premises.
  The resulting pair must still derive the stated conclusion. A negative
  unit closes a refutation directly when both sides match one cited
  equation under a single substitution, in either orientation. See
  `tests/atp/atp_unit_rewrite_checker.sh`. A clause can also carry
  disjoint instances of the same rewrite in several arguments. In
  this check all predicates, signs and literal positions stay fixed.
  Guards and rewritten arguments must agree on one substitution for
  the source clause.
  For untyped completion proofs, the strict checker validates a fresh
  `eq` test jointly with `eq(X,X) = etrue`, `etrue != efalse` and the
  encoding of a cited negative unit. The original disequality forces
  every model to contain two distinct elements. The checker still
  verifies each orientation, critical pair and rewrite separately.
  A separate case checks a fresh `ifeq` encoding of a Horn equality.
  Each antecedent must appear in order under one variable renaming.
  Every failed test must yield the right-hand side of the equation.
  Several Horn clauses may share that interpretation. The checker
  also accepts an earlier checked equality deletion and a symmetric
  negative equality. A ground disjunction of disequalities forces
  two distinct values. To use it, both the fresh truth constants'
  disequality and the nested conditional testing every disjunct must
  cite the same source clause.
  See `tests/atp/native_completion_encoding.sh`. For equality-free Horn
  predicate input, the checker binds every predicate to its original
  arity and checks freshness of the truth constant and `ifeq`. Each
  condition must match an occurrence in the original premise under
  one variable renaming. The final disequality must encode a cited
  negative goal. Each two-parent rewrite of that ground goal must
  change a single site using one instance of the cited equation,
  even when the parents already conflict.
  See `tests/atp/native_completion_predicates.sh`.

  When predicate clauses also contain equality, duplicating a
  one-element model need not preserve the equations. The checker
  therefore requires a cited positive unit and a cited negative goal
  with the same predicate. The original signature fixes the arity, so
  these literals contradict each other in every one-element model.
  A larger model can interpret the predicate as a function returning
  one of two values. The checker keeps both sides of each equality
  test, maps each predicate test to an equality with `true`, and
  checks all variable occurrences together. A ground alias can use
  `ifeq`, `true` and `false` once the disjunction of disequalities
  and its encoded goal justify all three symbols. Each alias still
  needs a fresh name and a well-founded definition. See
  `tests/atp/native_completion_mixed.sh`.
  The checker reads
  monomorphic typed first-order (TFF) formulas and type declarations in
  proofs and cited inputs. In strict mode it binds guarded integer
  formulas to their originals, checks fresh integer Skolem constants,
  and replays bounded clausification and explicit ground substitution.
  It checks binary resolution, duplicate-literal factoring, equality
  rewriting, integer evaluation, and polynomial identities. It also
  checks theory instantiation with one universal integer binder, a
  numeral witness and exact `$less` side conditions. For typed AVATAR
  certificates with inlined ground components, it checks integer
  difference constraints and a refutation
  citing a split clause and the contradiction of each component.
  For a ground fact in two first-order include expansions with
  the same axiom name and different bodies, strict replay can bind
  the second axiom by exact predicate and constant arguments. An
  unread record with the cited name blocks this route. See
  `tests/atp/native_include_axiom.sh`.
  For [large flat FOF libraries](pc_stream_fof.md), the checker can read
  up to 1,024 direct includes or scan one oversized file. The scan
  retains local formulas and cited axioms and checks name collisions
  across both sources before replaying the proof. It also covers one
  oversized flat CNF original, where it retains the cited clauses.
  For a bounded class of untyped AVATAR proofs over typed originals,
  it reconstructs the erased inputs, checks the sort tags and witnesses,
  and verifies the closing conflict. See `tests/atp/native_tff_sww.sh`.
  Other typed proofs with or without arithmetic are checked
  [step by step](typed_first_order.md#strict-replay-step-by-step).
  Unsupported steps and certificates return `Unknown`.
  The focused replay tests are `tests/atp/native_tff_replay.sh`.
* **`TFindProof`** in the THVMLink paclet (`wl/THVMLink/Kernel/ATP/`),
  which returns a `ProofObject`. Its methods and options are documented
  in the paclet's pages (`wl/THVMLink/docs/Symbols/TFindProof.md`,
  `wl/THVMLink/docs/Tutorials/AtpMethods.md`).
* **`TKnuthBendixCompletion`** in the same paclet, which runs the
  completion without a goal and returns the completed system, or the
  normal form of a term under it: the term is run as the goal
  `term == c` with `c` a fresh constant, and the bridge returns each goal
  side normalized under the final rules by `thvm_atp_normal_form`
  (`src/atp/normal_form.c`). Its page is
  `wl/THVMLink/docs/Symbols/TKnuthBendixCompletion.md`.
* **`TAtpComplete`** in the same paclet completes once and keeps the
  engine state for many queries (`TAtpNormalForm`, `TAtpEqualQ`), the
  handle v2's FullSimplify drives. The bridge keeps the state under a
  managed `AtpSystem` expression with its ordering copied out of the
  run's static config, and answers through the flatterm normalizer,
  which reads only the off-heap rule mirror, so other runs collecting
  the shared heap leave it intact. A completion stops at `MaxSteps` or
  at an allocation budget in heap cells (`thvm_atp_set_max_alloc`),
  both machine-independent.

At CASC-J13 (2026) FindProof placed 4th of 10 in UEQ (unit equality,
269 of 400) and 11th of 17 in FOF (91 of 400); CheckProof placed last in
ProoVer. [casc_j13_postmortem.md](casc_j13_postmortem.md) has the
analysis.

## Documents

* [roadmap.md](roadmap.md): the plan toward Vampire parity across the TPTP
  categories, ordered by what a hammer for TypeTheory needs, and how it is
  measured.
* [typed_first_order.md](typed_first_order.md): how FindProof reads typed
  first-order input (TF0), arithmetic (TFA), Booleans as terms (TX0) and
  polymorphism (TF1): the translation to FOF by monotonicity, why it is
  sound and complete, the evaluation and theory axioms of arithmetic, types
  as terms with a binary tag for TF1, and what it refuses.
* [higher_order.md](higher_order.md): how FindProof reads higher-order
  input (TH0 and TH1): type instantiation and the applicative encoding in
  TF0 (definitions unfolded, application symbols, lambda lifting and
  extensionality), the soundness argument, direct typed witnesses and
  checked finite interpretations of the original formulas.
* [finite_models.md](finite_models.md): the SAT-based finite model builder
  behind the Satisfiable and CounterSatisfiable answers: the CDCL solver, the
  encoding (miniscoping, flattening, splitting, grounding), symmetry breaking,
  the budget, the check that makes a claim sound, and where it runs in the
  schedule.
* [epr.md](epr.md): effectively propositional problems (no function
  symbols): Inst-Gen and fact-guarded grounding to SAT, lazy equality
  between constants, the core proofs and checked models, and where the lane
  runs.
* [saturation.md](saturation.md): when a saturation answers Satisfiable /
  CounterSatisfiable: the completeness argument for the clausal pre-pass
  and for the ifeq encoding of Horn sets, and the conditions the code
  checks before it claims.
* [avatar.md](avatar.md): AVATAR, splitting with a SAT solver in the
  clausal engine: the calculus, the guard layer (interned assumption sets,
  the component index, the incremental CDCL solver), the proof records and
  how CheckProof verifies them.
* [casc_strategy.md](casc_strategy.md): how FindProof proves competition
  problems: the problem pipeline, the transforms, the concurrent slice
  schedule, the engine loop, the proof output.
* [engineering.md](engineering.md): how the algorithms map to data
  structures: rule storage, the CP queue, discrimination trees, memos,
  flatterms, the build defines and setters, soundness probes, profiling.
* [algorithms.md](algorithms.md): the mathematics the engine implements:
  completion, orderings, matching and unification, redundancy criteria.
* [env_knobs.md](env_knobs.md): the `THVM_ATP_*` environment knobs.
* [starexec.md](starexec.md): building and running the competition
  tarballs (FindProof and CheckProof) the way StarExec does.
* [cli_process_methods.md](cli_process_methods.md): the
  `Method -> "<X>Process"` bridge to the external provers and the shared
  proof lift.
* [v2_find_equational_proof.md](v2_find_equational_proof.md): Wolfram 15's
  `FindEquationalProof` and `ProofObject` as observed, the step-by-step proof
  check THVMLink falls back on (`Kernel/ATP/ProofCheck.wl`), and the spec for
  v2's `FindEquationalProof` on `TFindProof`, with its test transcript. The
  recorded cases are [data/fep_w15_records.wl](data/fep_w15_records.wl).
* [vampire_port.md](vampire_port.md): Vampire and Prover9 options against
  their thvm equivalents.
* [guide.md](guide.md): the ENIGMA selection layer (`--guide`,
  `src/atp/guide.c`): integrations, inputs, compiled-in heads.
* [enigma_portfolio.md](enigma_portfolio.md): the pre-registered plan for
  learned selection against the CASC portfolio, with its frozen DEV-S
  list [enigma_devs.tsv](enigma_devs.tsv). Changes to it are dated
  amendments only.
* [ml_guidance.md](ml_guidance.md): the learned CP scorers behind
  `Method -> "ENIGMA"` and the GNN scorer.
* [atp_neural_selection.md](atp_neural_selection.md): the derivation-history
  design behind `src/atp/history.c` and its phase 0c results.
* [unification_roadmap.md](unification_roadmap.md): a design for unifying
  SMT (CDCL(T), theories) with completion.
* [prover_landscape.md](prover_landscape.md): a survey of the field's
  provers and their techniques.

## Code map

The engine is one translation unit: `src/atp/_.c` includes its modules in
build order.

| Concern | Files in `src/atp/` |
| --- | --- |
| state, the step loop, the run's lifecycle | `_.c`, `state.c`, `step.c`, `lifecycle.c`, `gc.c` (heap checkpoints, collection, trace materialization) |
| critical pairs: formation, emission, queue, weights | `cp_gen.c`, `cp_emit.c`, `cp_push.c`, `cp_store.c`, `cp_heap.c`, `cp_weight.c`, `overlap_index.c` |
| redundancy | `cp_interreduce.c`, `subsume.c`, `fv_index.c`, `ground_join.c` |
| rules and normalization | `rule_index.c`, `norm_paths.c`, `ordered_rewrite.c`, `lpo_cache.c` |
| the goal | `goal_check.c`, `goal_incr.c`, `goal_narrow.c`, `narrow.c`, `mnf.c` (Waldmeister's multiple-normal-forms goal search) |
| proofs | `trace.c`, `rule_journal.c`, `proof_cone.c` |
| flatterms | `ft.h`, `ft.c`, `ft_alloc.c`, `ft_match.c`, `ft_unify.c`, `ft_order.c`, `ft_norm.c`, `ft_splice.c`, `ft_ri.c`, `ft_cp.c`, `ft_cpq.c`, `ft_ac_eq.c`, `ft_ac_match.c` |
| Waldmeister fidelity | `wm_order.c` (CP emission order), `wm_intake.c` (axiom intake), `wm_drain.c` (interreduction order) |
| AC, precedence, Otter-loop passive demodulation | `ac.c`, `precedence.c`, `otter.c` |
| learned selection | `enigma_data.c`, `gnn.c`, `rerank.c`, `topk.c`, `guide.c`, `guide_models.c` (generated), `history.c` |
| diagnostics, IC primitives | `diag.c`, `prim.c` |

Outside `src/atp/`: the term-side orderings (`src/kbo/`, `src/lpo/`,
`src/rpo/`, `src/wpo/`), unification, critical pairs and rewriting
(`src/unify/`, `src/cp/`, `src/rewrite/`), the FOF clause core and
clausal saturation (`src/fol/`), congruence closure (`src/cc/`),
finite-model enumeration (`src/ffmep/`), the Waldmeister normalization
port (`src/wmfpa/`) and the `.pr` parser (`src/wald/`).

The CLI: `tools/atp_cli/main.c` holds `main` and the slice schedule
`SCHEDULE[]`, `knobs.c` the `KNOBS[]` table; the TPTP side is
`tptp_ueq.c`, `tptp_include.c` and `canon_input.c`; the problem
transforms are `curry.c`, `def_unfold.c`, `equals_encode.c`; the FOF and
Horn lanes are `fof_prepass.c`, `fof_split.c`, `horn_back.c`,
`horn_release.c` and `ifeq10.c`; `tff_erase.c` translates typed (TF0)
input to FOF, `tff_arith.c` adds its arithmetic (TFA), `tff_fool.c`
translates Booleans as terms (TX0) to TF0 and `tff_tf1.c` polymorphic input
(TF1) to one sort; `thf_read.c` reads higher-order (TH0) input and
`thf_encode.c` encodes it in TF0. The direct typed searches are
`thf_witness.c` and `thf_model.c`. `szs.c` and `provenance.c` write the SZS
output and the proof; `problem_features.c` and `lane_gates.c` compute the
problem features and the static gates of the ENIGMA lanes. The engine
layer it compiles is `tests/atp/test_atp_wolfram_bench.c`.

## Entry points

```c
AtpState *s = thvm_atp_init(kbo_cfg, /*step_cap=*/100000);
thvm_atp_set_lpo(s, lpo_cfg);          // optional: LPO mode
thvm_atp_add_equation(s, lhs, rhs);    // axioms
thvm_atp_set_goal(s, gl, gr);          // proof goal

while (thvm_atp_step(s) == ATP_RUNNING) { /* ... */ }
// then ATP_PROVED, ATP_REFUTED, ATP_TIMEOUT, ATP_QUEUE_EMPTY or ATP_ABORTED
```

`thvm_atp_step` (`src/atp/rerank.c`) pops the best CP, normalizes both
sides, joins it or adds it as a rule, then interreduces and checks the
goal. From the CLI (`TPTP` names the directory holding `Axioms/`):

```sh
make bin/FindProof
TPTP=~/.cache/thvm/casc ./bin/FindProof --schedule --szs --proof --wall=30 problem.p
./bin/FindProof --check --szs proof.p
```

The checker keeps predicate heads with more than 16 arguments intact.
Direct binary resolution checks the entire pivot and the substituted
resolvent, including a final pair of complementary units. For untyped
resolution, the second parent starts at the first free variable index of
the first parent. A 54-variable clause and a ground unit can share the
64 available variables without overlapping.

For a wide resolution step, the [clause checker](../../tools/atp_cli/pc_wide_resolution.c)
can use 256 parent variables and match up to 256 surviving literals.
It also handles short clauses whose predicates exceed the ordinary
64-variable budget. It unifies an opposite-sign pivot, then matches
the remaining literals against the conclusion. In a branch ending at
`$false | ~s`, the empty disjunct contributes no literal. The guard
`~s` must still match with its sign intact. It starts with structured literals and prefers
ones sharing variables with previous matches. Every occurrence must
match, including both copies of a duplicate merged by factoring. The
search has a budget of 65,536 term visits and candidate checks shared
across the pivot choices. Exhaustion leaves the step unconfirmed by
this test. Saturation still omits wide clauses.

Wide functions, including both sides of an
equality and nested arguments, retain the separate curried encoding and
its Horn restriction. Run `bash tests/atp/atp_wide_predicate_checker.sh`
to check strict replay across the arity boundary.

## Tests

`tests/atp/` holds the track's tests (built by [atp.mk](../../atp.mk) and
listed in `ATP_TESTS`), its shell gates (`atp_*.sh`), the diagnostic
probes (`make probes`), the `.pr` problems of `tests/atp/data/` and the
FindProof soundness corpus (`tests/atp/soundness/`). `bin/test_atp` is
the engine regression suite; `test_atp_ft*`, `test_ft*`, `test_ac` and
`test_lpo_cache` cover the flatterm stack, AC and the caches; the
`*_deep` tests pin the deep-term walks; `test_atp_wolfram_bench` runs one
`.pr` problem (`tools/baselines/wm_pr/`) and is what the Waldmeister pins
measure:

```sh
make bin/test_atp_wolfram_bench
THVM_ATP_WALDMEISTER=1 THVM_ATP_LAZY_NORM=1 ./bin/test_atp_wolfram_bench \
    tools/baselines/wm_pr/WolframAxioms__OrAssociativity.pr 500000 280
```

The bench runs its own configuration, not the one `TFindProof` sends (OrAssociativity of
`"WolframAxioms"` takes 735 rules there and 775 under `TFindProof`), and none of the engine
switches ATP.wl sets at load. To time exactly what `TFindProof` runs, capture its engine call once
in a kernel and replay it without one, with ATP.wl's environment; the output line carries a hash
of the whole proof wire, so a change that keeps the proof byte-identical keeps the hash, and
`THVM_ATP_PROFILE=2` adds the phase report:

```sh
CAP_OUT=oa.txt CAP_THM=OrAssociativity wolframscript -f wl/scripts/capture_run_proof.wls
make bin/atp_replay
THVM_ATP_FLATTERM=1 THVM_ATP_KBO_FLAT=1 THVM_ATP_CP_INDEX=1 THVM_ATP_TRACE_MAX=4194304 \
    bin/atp_replay oa.txt
```

The C portfolio in `tools/atp_cli/tptp_portfolio.c` accepts a path and problem text and returns
a status line followed by the proof or model. The adapter in `wl/THVMLink/CSource/thvmlink_tptp.c`
passes `input` for the path when `TFindProof["TPTP" -> text]` supplies the text directly.
The CASC and TPTP benchmarks exercise this portfolio. The `bin/tptp_inproc` test driver
calls the same LibraryLink entry without a Wolfram kernel. It needs the LibraryLink C headers
to build. The linker drops unused compiler entries in this driver, `bin/atp_replay` and
`bin/test_atp_clausifier_reload`. These C targets can build without generating the runtime
source blob. `tests/atp/check_driver_build.sh` checks both platform recipes.
Passing several files in one process checks for state left behind between calls.

The solver resets shared parser and model state before it enables the per-solve
allocator. A preceding standalone type erasure can leave declarations allocated
by the C library. They must be freed by that library, even when the new call
expires before parsing. On exit, the solver resets its state again before
releasing the remaining allocations for that call.

```sh
make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>
TPTP=<TPTP root> bin/tptp_inproc --wall=15 --proof Problems/PUZ/PUZ001+1.p
```

On one core, standalone `FindProof --schedule` uses the same C portfolio for
untyped clauses (CNF), first-order formulas (FOF) and higher-order formulas
(THF). It takes the path from the command line for includes and proof citations.
No LibraryLink headers or Wolfram kernel are needed to build or run this entry.

```sh
make bin/FindProof
THVM_ATP_SCHED_MAX_PAR=1 bin/FindProof --schedule --wall=15 --szs --proof \
  tests/atp/data/ueq/PUZ164-1.p > puz.tstp
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 bin/FindProof --check --szs puz.tstp
```

Set `--cores=N` to choose the number of workers. It implies `--schedule`
and takes precedence over `THVM_ATP_SCHED_MAX_PAR`. The unit-equality
portfolio can also split its work across a [pool](#parallel-unit-equality).
Typed first-order input, explicit lanes, history export, per-slice error
logs and disabling the model or first-order search keep the
[separate command-line invocations](casc_strategy.md#3-the-portfolio-concurrent-slices).

On untyped first-order problems, the portfolio looks for
[application laws that imply a fixed point](fixed_point.md). It also tries
[Horn detachment](detachment.md#ordinary-horn-clauses) on clausal input
and clausified first-order formulas. Both searches emit proofs in the
original signature.
With evidence of two distinct objects,
[resolution with an isolated variable](isolated.md) can remove
a universally quantified equality from a disjunction. This search
can also refute an equation between distinct double-quoted objects.
For a [ground disequality](ground_join.md), the portfolio also tries
to prove every difference with a small set of equation instances.
The checker closes the last step by congruence on the cited parents.
The [opening finite-model search](finite_models.md#where-it-runs)
can pause for short clausal refutation attempts before continuing
with the same solver. On first-order formulas the in-process portfolio
also tries [shallow premise selections](casc_strategy.md#first-order-premise-selection)
based on the symbols in the goal.

On unit-equality (UEQ) problems the portfolio checks for a conditional
encoding of modus ponens. The [detachment search](detachment.md) constructs
an equational proof of the target from the supplied postulates.
For a relation algebra the [relation order search](relation_order.md)
derives Boolean and converse laws from the input equations.
For recursive equations, [constructor search](constructor_search.md)
tries ground witnesses and records how the two sides meet.
With both absorption laws the portfolio tries a [ground order proof](lattice_order.md) when the remaining
lattice laws are present. It allows 0.008 of the wall, capped at 0.20 s.
It then tries a [finite lattice model](finite_models.md#finite-lattice-witnesses).
With one idempotent and self-distributive operation it tries a
[finite action](finite_models.md#self-distributive-actions). It checks each
candidate against the original input. The model probes get 0.008 of the wall, capped
at 0.25 seconds. Cancellation laws with explicit division enable a
[quasigroup model search](finite_models.md#quasigroup-witnesses).
An unsuccessful attempt leaves the ordinary searches available.

On up to 600 unit equations the single-process portfolio next starts the
[small-domain search](finite_models.md#where-it-runs) (`fmb-small`). A larger
grounding waits for the main model search, which can reuse the same solver.
The parallel drivers make this probe once before forking. Selecting a
single lane skips this step.

Above 600 clauses, if every input record was already a unit equation,
the portfolio opens with three [SInE premise selections](vampire_trace.md).
Each has a limit of 0.02 of the wall left after loading. The limits on depth
increase, but the selected sets need not be nested because the thresholds
also change.

| Vampire 2025 strategy | Depth | Tolerance | Generality threshold |
| --- | --- | --- | --- |
| `ueq-v25-00` | 2 | 3 | 8 |
| `ueq-v25-33` | 4 | 1.5 | 20 |
| `ueq-v25-18` | unlimited | 2 | 0 |

The `ueq-vamp-slsq64` probe follows entry 18 on these inputs. It selects
with the same parameters, then uses Discount with a SInE split queue for
0.012 of the wall. It runs once in the opening. The later full search
keeps its own share. All SInE selections in the one-process opening can
reuse the original symbol index, even across intervening strategies.
Each search computes its own candidate set and selection order.

An exhausted subset cannot give a satisfiable answer. On a refutation,
the proof cites the original input clause numbers. The three strategies
also run individually with `--ueq-lane` and appear in the multi-core
slice list for the same large inputs. The chain regressions in
`tests/atp/atp_inproc_ueq_sine.sh` replay each proof with the checker.

On a pure UEQ problem the portfolio runs the applicable `UEQ_STEPS` in order. Each step has a fraction of
the wall time left after loading. A step that gives up early leaves time for later searches.
The ordinary opening uses fifteen entries from Vampire's 2025 unit equality schedule, starting with
entry 9. Entry 21 includes [function definition introduction](vampire_trace.md#function-definition-introduction)
with `fdi=128`. Five short probes interleave these entries with searches that would otherwise
start much later. Outside the large-input opening they try `encompass`, `ueq-vamp-plsq`, `ueq-v25-39`, `ueq-vamp-cmin` and
`ueq-vamp-slsq64` for 0.006 to 0.018 of the wall each. Their full searches start afresh.
Each clausal search drops its temporary symbols so the next search numbers symbols as it
would in isolation. Selecting a single lane skips its probe.

The main finite-model search gets 0.04 of the wall (at most 3 s). Entry 30
then uses lexicographic path ordering for 0.012 of the wall. On inputs with a
[conditional projection law](finite_models.md#conditional-equations) it gets
0.075 outside the large-input opening. Entry 30 starts estimating at
five percent of the simulated budget. It uses both age and weight when
deciding whether to admit a clause and keeps those admitted earlier.
The projection law also enables
`ueq-guarded` for 0.075 of the wall. It runs Discount with Knuth-Bendix ordering, arity precedence
and [congruence subsumption](saturation.md#congruence-subsumption). This lets the
prover certify saturation even when no finite model exists.

The next slot spends at most 0.04 of the wall on one strategy.
The choice uses the original clauses, including the negated goal. It is the
same for the single-process search and the multi-core slice list.

| Input | Strategy | Share | Search |
| --- | --- | --- | --- |
| Two clauses | `ueq-v25-40` | 0.016 | Discount with partial redundancy and disjoint SInE queues |
| Both absorption laws | `ueq-v25-41` | 0.040 | Otter with partial redundancy and forward ground joinability |
| Three clauses without the absorption pair | `ueq-v25-43` | 0.040 | Split limited resource search with function definition introduction at 1024 |
| More than three clauses, no absorption pair, a conditional projection law | `ueq-v25-34` | 0.040 | SInE ages, forward ground joinability and a 0.68 non-goal weight |
| More than three clauses, neither pattern | `ueq-v25-42` | 0.040 | Split limited resource search with preordered forward demodulation |

A named run (`--ueq-lane`) can use any of the five on any UEQ input.
The longer `encompass` and `twee-raw` searches each give up 0.02 of the wall
to make room for this slot.

Next come `equals`, best-first narrowing for existential goals (`narrowq`)
and `ueq-v25-28`. Entry 28 gets up to 0.35 of the wall for a limited
resource strategy with `kws=precedence` and `kmz=on`.

Entry 39 uses unary-first precedence and guesses goals from function
symbols that occur in at most four input formulas. For 5 to 600 original
unit equations, the portfolio checks for a unary symbol anywhere in the
input and a strict majority of positive equations marked by goal guessing.
The symbol count and the unary flag come from the same traversal.

If both conditions hold, the positive ground equations decide the
placement of the longer search.

- If two or more marked ground equations have a function of arity at
  least two at the head of either side, the full search moves from
  the end of `TPTP_UEQ_FOLLOW` to just before entry 28.
- With no positive ground equations the full search moves to just
  after entry 28. Both placements get up to 0.35 of the wall. The
  planning horizon affects which clauses are kept, even for proofs
  that finish much earlier.
- In the remaining mixed case entry 39 stays at the end. Entry 30
  gets 0.04 of the wall unless it already has the conditional slot.

All cases keep the opening probe. The multi-core slice list uses the
same decisions.

The longer `encompass` search, short completion searches and `twee-raw`
follow. Like the standalone lane, `twee-raw` starts with the Waldmeister
completion preset and applies the Twee
overrides for selection, joining and interreduction. It skips canonical input ordering.
If model search can resume or stopped at its time limit and the problem has at most
600 clauses, entry 28 and subsequent searches reserve up to 0.04 of the
wall (at most 14 s) for a second model search.

Subject to the overall deadline, the remaining lanes of `TPTP_UEQ_FOLLOW` then share 0.42
of the wall. Their settings follow [Vampire's search order](vampire_trace.md#a-lane-that-follows-vampires-search).

| Lane | Vampire strategy | Share |
| --- | --- | --- |
| `ueq-vamp-ikws` | `dis+1002_2` with `kws=inv_precedence` | 0.38 |
| `ueq-vamp-slsq` | `dis+10_1024` with `slsq` and `ss=included` | 0.37 |
| `ueq-vamp-plsq` | `dis+10_1024` with `plsq` and `fgj=on` | 0.31 |
| `ueq-vamp-ufreq` | `lrs+11_12` with `to=lpo` and `sp=unary_frequency` | 0.42 |
| `ueq-vamp-cfreq` | `lrs+10_2` with `to=lpo`, `sp=const_frequency` and `fd=preordered` | 0.23 |
| `ueq-vamp-ufirst` | `lrs+10_5` with `sp=unary_first`, `kws=precedence` and `gtg=exists_all` | 0.23 |
| `ueq-vamp-cmin` | `lrs+10_1` with `to=lpo`, `sp=const_min`, `plsq` and `ss=axioms` | 0.21 |
| `ueq-vamp-s2a` | `lrs+10_7` with `to=lpo`, `s2a=on` and `fgj=on` | 0.24 |
| `ueq-vamp-anc` | `dis+1011_32` with `to=lpo`, `anc=all` and `sac=on` | 0.29 |
| `ueq-vamp-slsq64` | `dis+10_4` with `slsqr=64,1`, `s2a=on` and `ss=axioms` | 0.28 |
| `ueq-vamp-ott-arity` | `ott+10_20` with `tgt=full`, `spb=intro` and `kws=inv_arity_squared` | 0.12 |
| `ueq-vamp-ott-avsq` | `ott+1666_2:3` with `to=lpo`, `avsq=on` and `bce=on` | 0.09 |
| `ueq-v25-39` | entry 39: `lrs+10_5` with `kws=precedence`, `bd=all`, `lwlo=on` and `lrd=on` | 4.0 |

These shares are relative weights. At a 15 s wall the list gets up to 6.3 s including
the repeat searches. The final entry can use all the time left in this list. The clausal
configurations of `TPTP_UEQ_CLAUSAL` and the superposition lists share any remaining time.

`--ueq-lane=NAME` runs one of those steps alone with the whole wall (a step of `UEQ_STEPS`, `detachment`, `relation-order`, `lattice-order`, `lattice`,
`action`, `quasigroup`, `fmb`, a configuration of `TPTP_UEQ_FOLLOW` or `TPTP_UEQ_CLAUSAL`, or `kws-prec`, the step entry 28
replaced), to time the lanes one by one, and
`tools/casc/fit_inproc_ueq.py` simulates schedules on such runs, on runs of the lanes under the
limited resource strategy at their slot walls (which plan their pruning against the wall), and on
runs of the finder alone (`THVM_TPTP_LANE=fmb`). `tools/casc/fit_inproc_ueq_slots.py` fits the
slots of the steps and of the `TPTP_UEQ_FOLLOW` lanes together, from a table of every step alone
on every problem.

### Parallel unit equality

The standalone drivers `bin/FindProof --cores=N` and `bin/tptp_inproc --cores=N`
share the process pool in `tools/atp_cli/tptp_pool.c`. The LibraryLink entry
itself remains a single call in the kernel. For other input, FindProof uses
the general schedule and the test driver runs a single LibraryLink call.

For more than one worker the parent parses and classifies the problem,
tries the initial algebraic and small-domain probes, and lists the applicable
slices. It forks inside the standalone call, so each worker inherits the
input clauses with copy-on-write memory. Each gets the same prepared
problem, including the original include records. A short search can start
without paying for another parse. The library used in the Wolfram kernel
does not install the process dispatcher.

Following Vampire's `runSchedule` in `CASC/PortfolioMode.cpp`, up to half
the workers start with the three unlimited unit equality strategies
(`TPTP_UEQ_CHAMPIONS`, `CASC/Schedules.cpp:5223-5225`). The others start
with the timed searches from `UEQ_STEPS` and `TPTP_UEQ_FOLLOW`. A shared
counter assigns the next slice when a worker finishes. Each worker can
reuse its own premise index on large inputs. The finite-model search
gets its two time allowances together because a later slice may run on
another worker. Once the list is exhausted it repeats with doubled limits
up to the overall deadline.

Vampire enables input shuffling and randomized traversal on these
repeats (`CASC/PortfolioMode.cpp`, `Shell/Options.cpp:222-225`).
FindProof leaves the first pass in its usual order. On later passes a
clausal slice gets a deterministic seed from its ticket, independent of
the worker. It shuffles the preprocessing units and their entry into
saturation, breaks ties within each precedence tier and primary key,
and shuffles each new batch of conclusions before processing it.
Clause numbers and proof references stay attached to their clauses.
When the worker reuses a premise index the shuffle starts after selection.
A repeated completion slice uses the same ticket convention to change
the order in which the engine receives its equations. Symbol precedence,
the original equation numbers and their definition references stay
fixed. The first pass, named lanes and model searches retain their
ordinary order. The seed determines the permutations, while time
limits and imported lemmas can still affect the search.

Each worker writes its entire answer to a private temporary file before
notifying the parent. The parent returns the first complete answer, stops
the other searches and waits for every worker. `THVM_TPTP_TRACE=1` prints
the worker count, slice starts, shuffle seeds and exits. To replay a parallel run use
the problem path recorded in the proof.

```sh
bin/FindProof --cores=4 --szs --wall=15 --proof tests/atp/data/ueq/COL006-5.p > col.tstp
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 bin/FindProof --check --szs col.tstp
```

With `--share` the slices exchange lemmas, as the experts of Denzinger and Fuchs's teamwork
completion do (`tools/atp_cli/lemma_share.c`). The parent maps a log in shared memory before it
forks. A clausal lane keeps the positive unit equations it activates with no assumptions, over
the problem's own symbols and of at most `THVM_ATP_SHARE_MAXW` symbols, and counts the clauses
each rewrites (`g_cnf_use_hook`). Every `THVM_ATP_SHARE_EVERY` steps it publishes the
`THVM_ATP_SHARE_K` live ones that rewrote the most, as teamwork's referees judge a result by its
use, as text over the reader's names, so every lane reads it into its own signature. With proofs
on, the entry also carries the steps of the lemma's derivation the lane has not logged yet,
renamed into its namespace `lm<process>x<lane>_` (record names, cited parents, and the symbols
Vampire's preprocessing introduced). A lane imports once, after its first step, the
`THVM_ATP_SHARE_START` most used lemmas of the log it does not already know (`cnf_known`: its
unit equations do not rewrite the lemma to a tautology or a subsumed clause), at its present
age; `THVM_ATP_SHARE_START=0` imports `THVM_ATP_SHARE_K` every `THVM_ATP_SHARE_EVERY` steps
instead. A proof that cites an imported lemma is preceded by the logged steps it needs, followed
across lanes. Every lane's clause set extends the problem conservatively, so an imported lemma
keeps refutations and saturations sound. On 357 hard UEQ problems at 15 s sharing is neutral: 135
against 135 without at 4 cores and 170 against 172 at 16 cores, with 25 and 47 proofs citing an
imported lemma. Importing all along disturbs the searches in flight, the champions' most (4
cores: 130 against 135 by use, 124 against 137 by weight). Publishing and importing take under
0.3% of the lanes' time. `THVM_TPTP_TRACE=1` prints each lane's lemmas out, in and given, and
its seconds spent sharing (`tptp lane ... shared`), and the log's size per lane (`cores shared`).

On other untyped input (FOF, and CNF beyond unit equality) the portfolio runs the finite-model
finder's first slot and two short opening slots (`TPTP_OPEN_SLOTS`), then the EPR branch or the clausal lists in order, each for a fraction of the
time left: `FOF_SUP_VAMP`, `TPTP_VCASC_LANES`, `TPTP_VCASC2_LANES`, `TPTP_VORDER_DUAL_LANES`, the
SInE, unfolding and reverse-polarity lanes, `FOF_SUP_VAMP_XTRA` and `sup-av`; then the finite-model
finder resumes, the UEQ lanes run, and FOF input is clausified again with naming for a last pass.
FOF input of 12 to 511 clauses replaces those lists by one fitted table of lanes and slots,
`TPTP_SMALL_SLOTS`, and larger FOF input runs `TPTP_LARGE_SLOTS` before them, above 2,000 clauses also before the model
search
([casc_strategy.md](casc_strategy.md#first-order-inputs-fitted-slots)).
The two `TPTP_VCASC` lists hold Vampire 5.0.1 casc strategies as the clausal engine runs them
([vampire_port.md](vampire_port.md), `tools/casc/vstrat.py`). `tools/casc/fit_inproc.py` fits such a
list: it reads runs of each candidate lane alone (`THVM_TPTP_LANE`) and a traced run of the
portfolio (`THVM_TPTP_TRACE`), and counts the problems a phase inserted after a given list decides
against those it delays past the wall, with the lists after it optionally scaled down to pay for it
(`--scale`). The runs alone predict a shorter slot only for lanes without lrs (Vampire's limited
resource strategy), which plan their pruning against their own wall, so a fitted list counts only
after a paired run of the portfolio with and without it.

The clausal lanes named in `TPTP_VORDER_LANES` run Vampire's passive container and generation
order (`FofPpCfg.vorder`, [vampire_trace.md](vampire_trace.md)): each of them answered more of the
core lists' problems with it than without at 15 s, in paired reruns of the problems that changed.
`tests/atp/atp_inproc_vorder.sh` checks one such lane alone (`THVM_TPTP_LANE`), and with `TPTP`
set, nine problems where the order once answered against the TPTP status. After
`TPTP_VCASC2_LANES`, `TPTP_VORDER_DUAL_LANES` runs a lane of `FOF_SUP_VAMP` and one of
`FOF_SUP_VAMP_XTRA` in the other mode, for 0.1 s and 0.2 s of a 15 s wall: `vamp-lpo-sac-vo` with
the order (it proves NUM860+1) and `vamp-x-urrs2a-nv` without it (PRO002+3).

The solver runs on its own heap of 2^26 cells. A completion lane
(`tools/atp_cli/embedded_completion.c`) collects the cells past what the solver built before it as
FindProof's engine collects its heap: they become two semi-spaces for `thvm_atp_gc_collect`, with
an eighth on top as a permanent tail for the proof-only trace (`gc_embedded_lane_begin`,
`src/heap/collect.c`). So a lane runs as long as its live set fits, records the trace to the cap
FindProof `--proof` uses, and its RSS guard (512 MB of growth) bounds the memory outside the heap,
whose mapping bounds the rest. `tests/atp/atp_inproc_lanes.sh` checks the proofs of lanes that
once lost them.
