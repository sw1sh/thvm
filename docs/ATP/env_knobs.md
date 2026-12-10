# ATP environment knobs

The ATP (automated theorem proving) rows of the runtime knob index, split
out of [../NN/env_knobs.md](../NN/env_knobs.md), whose conventions apply
here.

The ATP engine + `bin/FindProof` CLI read well over 200 `THVM_ATP*` /
`THVM_FOL*` / `THVM_PROOFCHECK*` variables. Every STRATEGY knob is
discoverable via `bin/FindProof --list-knobs` (a 183-row
`--flag -> env -> Method-name` table -- each CLI flag is exactly an env
setter); the engineering-level subset is documented in
`docs/ATP/engineering.md`. The rows below are the load-bearing
operational ones.

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_ATP_RSS_ABORT_MB` | 8192 (schedule slices: 4500) | Live-RSS GROWTH abort cap (MB, `0` disables): bounds the run's own RSS growth over the baseline sampled at its first step-0 poll, and the run degrades to a clean SZS `ResourceOut` instead of flooding the host. Growth-relative (not absolute) so a large-ambient host process -- WolframKernel after a cold-JIT `TNetTrain` sits at 8-9 GB for a while -- does not insta-abort every following proof (the silent post-train `$Failed` wedge). |
| `THVM_ATP_SCHED_MAX_PAR` | 5 | `--schedule` concurrency width (clamped to the slice count). The StarExec run script pins it to the core count. At 1 the lanes run in turn, each to its own limit ([casc_strategy.md](casc_strategy.md) section 3.3). |
| `THVM_ATP_FMB` | on | The finite model builder ([finite_models.md](finite_models.md)); `0`: a concurrent schedule does not launch the `fmb` lane, and the lane (in the one-core lists, or `--fmb-slice=2`) gives up at once. |
| `THVM_ATP_FMB_SLICE` | unset | `2` (the `fmb` lane, `--fmb-slice=2`): clausify any input, unit equality included, run the finite model builder alone over the whole wall, then give up. |
| `THVM_ATP_EPR_SLICE` | unset | `2` (the `epr` lane, `--epr-slice=2`): on effectively propositional input, run Inst-Gen and grounding to SAT ([epr.md](epr.md)) alone over the whole wall, then give up. |
| `THVM_ATP_EPR_GROUND` | 1e7 | Literals up to which the `epr` lane grounds the whole problem (and may claim a model); past it, Inst-Gen. `0` forces Inst-Gen. |
| `THVM_ATP_VERBOSE` | off | Restore engine progress chatter on the quiet competition path (same as `--verbose`); in process (`bin/tptp_inproc`), each UEQ step's status and time, a lane's engine status and why it withheld a proof. |
| `THVM_ATP_PUSH_BATCH` | on from four threads | `0` / `1` forces it off / on. On, the walk former hands each treated critical pair to a batch; a flush treats the chunk in contiguous runs over the threads, then pushes in formation order (`src/atp/push_batch.c`). The trace and queue are byte-identical at any thread count. |
| `THVM_ATP_PUSH_THREADS` | `TFindProof`: the CPUs the process may run on, at most 8; `TAtpComplete` (the handle `Simplify` calls inside the kernel): the kernel's `ParallelThreadNumber`, at most 4 | Threads that treat push batches, the caller included (`sched_getaffinity` on Linux, so a cpuset is honoured); overrides both defaults. `1` keeps the treatment on the caller. |
| `THVM_ATP_PUSH_REUSE_CAP` | 1048576 | Freed flatterm cells a push-batch worker keeps for its own allocations; the rest go to the caller's arena after each flush. Lower bounds memory tighter but costs time (OrAssociativity at 8 threads: 16K cells 11.9 s and +8% peak RSS, 1M 11.2 s and +20%, no cap 10.0 s and +66%, growing with the run). |
| `THVM_ATP_PUSH_BATCH_CHUNK` | 2048 from four threads, else 8 | Pairs per push-batch flush. One thread: larger chunks lose cache locality (OrAssociativity +3% at 8, +9% at 128). Eight threads: small chunks lose to the wake-ups (23.7 s at 8, 9.9 s from 512 up). |
| `THVM_ATP_FT_LIVE` | off | `1`: print the run's live flatterm cells over every arena when the state is freed (`ft-live cells=`); the total must not depend on `THVM_ATP_PUSH_THREADS`. |
| `THVM_ATP_PROFILE` | off | `1`: per-phase wall-time breakdown after each run; `2`: also the detail counters (push-normalize parts, discrimination-tree and memo counts). Printed by `thvm_atp_profile_print` (`src/atp/profile.c`) from the bench, `bin/FindProof` and THVMLink's run_proof, so `bin/atp_replay` and `TFindProof` print it too. |
| `THVM_ATP_DIAG` | off | Diagnostics level. |
| `THVM_ATP_TRACE_MAX` | (impl) | ATP proof-trace capacity. |
| `THVM_ATP_RULE_TRACE` | off | Print each rule as it is added (trajectory A/B debugging). |
| `THVM_ATP_GC_MB` | (impl) | Lower the ATP heap-GC trigger (MB) to collect more often. |
| `THVM_ATP_GC_STRESS` | off | `1`: collect at every safe point (every trigger test answers yes), so a Term held across one without a root fails on the next collection. Debug only; `make atp-gc-stress` runs the ATP tests under it, once per release. |
| `THVM_ATP_HEAP_ABORT_FRAC` | (impl) | Semi-space fraction past which the saturation aborts cleanly. |
| `THVM_ATP_WALDMEISTER` | off | Bench shorthand for the Waldmeister-preset runtime knobs (SelectionRatio 51, RHSInterreduce, UnfailingCP, lazy normalize, ...). |
| `THVM_ATP_SINE` / `_SINE_TOL` / `_SINE_GT` / `_SINE_RC` | on / (impl) | SInE axiom selection on oversized knowledge bases; `THVM_ATP_SINE=0` disables. |
| `THVM_ATP_ENIGMA_EXPORT` | unset | Path to a TSV: record per-CP features and, on PROVED, append proof-DAG-labelled rows (the ENIGMA training corpus). |
| `THVM_ATP_CP_DATASET` | unset | When set to a filename, capture the ENIGMA CP dataset (WL bridge). |
| `THVM_ATP_THF_COMPREHENSION` | off | Higher-order (TH0) input: `1` adds the comprehension constants of [higher_order.md](higher_order.md) (K, I, pointwise `not`/`and`/`or`, equality sections) for every function type in use; `2` also gives up at once on input without a `thf(` record (the `thf-comp` lane). Same as `--thf-comprehension`. |
| `THVM_ATP_THF_PARTIAL` | off | Higher-order (TH0) input: `1` turns existentials into higher-order Skolem functions and adds a symbol for each partial application of a constant that has a bound variable's type ([higher_order.md](higher_order.md)); `2` also gives up at once on input without a `thf(` record (the `thf-partial` lane). Same as `--thf-partial`. |
| `THVM_ATP_THF_ABSTRACTIONS` | off | Higher-order (TH0) input: `1` adds a symbol for each abstraction of a subformula of the conjecture (an atom included) over free variables whose types a bound predicate variable takes ([higher_order.md](higher_order.md)). Same as `--thf-abstractions`. |
| `THVM_FOL_AGE_RATIO` | 5 | FOF clausal pre-pass pick-given interleave (1 pure FIFO, 0 pure best-first). |
| `THVM_FOL_GOAL_TIER` | on | FOF pre-pass conjecture-ancestry selection tier; `0` drops it. |
| `THVM_FOL_INDEX` | on | FOF pre-pass literal indexing (partner lists + subsumption buckets); `0` restores the full scans (byte-identical trajectory). |
| `THVM_FOL_LPO` | off | `1` uses lexicographic path ordering with the clausal precedence. `0` selects Knuth-Bendix ordering. Set with `--fol-lpo`. |
| `THVM_FOL_SP` | lane default | Clausal symbol precedence. `0` label order, `1` rare symbols first, `2` common symbols first, `3` higher arity first, `4` lower arity first. Set with `--fol-sp`. |
| `THVM_FOL_SPB` | lane default | Clausal precedence boost. `0` none, `1` goal symbols, `2` unit-clause symbols, `3` goal then unit-clause symbols. Set with `--fol-spb`. |
| `THVM_FOL_SUP` | off | Superposition calculus in the FOF clausal pre-pass (`cnf_set_sup`): equality literals below predicate literals, equality literals ordered by the multiset of their sides, factoring, equality resolution and equality factoring on eligible literals only, superposition into the non-smaller side of an equation. |
| `THVM_FOL_DISCOUNT` | off | Discount given-clause loop in the FOF clausal pre-pass (`cnf_set_discount`): only active clauses simplify (subsumption, demodulation); the given clause is re-checked as it activates and then backward-simplifies the active set. `0` keeps the Otter loop. |
| `THVM_FOL_FSR` | off | Forward subsumption resolution before splitting and at selection of a given clause. `1` enables it in every clausal attempt, `2` enables it in Discount attempts, and `0` disables it. Same as `--fol-fsr`. |
| `THVM_FOL_BSR` | off | Backward subsumption resolution when a given clause activates (`1` enables). Same as `--fol-bsr`. |
| `THVM_FOL_URR` | off | Unit-resulting resolution (`1` empty clause only, `2` full unit derivation). Same as `--fol-urr`. |
| `THVM_FOL_DER` | off | Destructive equality resolution (`X != t \| C => C{X->t}`, `1` enables). Same as `--fol-der`. |
| `THVM_FOL_BR` | on | Ordinary binary resolution (`0` disables, typically paired with `THVM_FOL_URR=2`). Same as `--fol-br`. |
| `THVM_FOL_UNFOLD_DEFS` | off | Prune unused propositional equivalences, propagate ground units, eliminate pure predicates, and unfold non-recursive function definitions before clausal saturation (`1` enables). Same as `--fol-unfold-defs`. |
| `THVM_FOL_REV_POL` | off | Reverse polarity of non-equality literals during literal selection (`1` enables, matching Vampire negative selection numbers). Same as `--fol-rev-pol`. |
| `THVM_FOL_KWS` | `0` | KBO symbol weight scheme (`0` constant, `1` arity, `2` inverse arity, `3` arity squared, `4` precedence). Same as `--fol-kws`. |
| `THVM_FOL_AGE_DEPTH` | off | Derivation-depth age queue (`1` orders age-lane picks by `(depth, priority, id)` min-heap instead of FIFO insertion order). Same as `--fol-age-depth`. |
| `THVM_FOL_TRACE_GIVEN` | off | `1`: print each clause the clausal engine (`src/fol/sat.c`) activates to stderr as `[TG] active: N. <eligible literals> \| <rest> <- (guards) [rule parents] {id,step,nSel,w,a,pri,goal}`, in the layout of Vampire's `--show_active`, for `tools/vampire_align/align.py` ([vampire_trace.md](vampire_trace.md)). It also prints each input clause handed to the engine as `[TP] final: N. <clause> {goal:G}`, Vampire's clause number first, in the layout of Vampire's `--show_preprocessing` `[PP] final:` lines (`align.py --input`). |
| `THVM_FOL_TRACE_NEW` | off | `1`: print each conclusion of the clausal engine (`src/fol/sat.c`) to stderr as `[TN] new: <literals> [rule parents] {step}` when it enters forward simplification, the counterpart of Vampire's `--show_new`, for `tools/vampire_align/align_new.py` ([vampire_trace.md](vampire_trace.md)). |
| `THVM_FOL_VAVATAR` | off | `1`: AVATAR in the clausal engine as Vampire 5.0.1 runs it with its defaults (`aac=ground`, `anc=known`, `amm=on`): the component names of `Saturation/Splitter.cpp`, its MiniSat under the model minimizer (`src/vsat/`) and the model update after each given clause's conclusions. Vampire's AVATAR options follow as `key=value` pairs separated by `:`, e.g. `aac=none:anc=all:amm=off` ([vampire_trace.md](vampire_trace.md)). Needs AVATAR on. Same as `--fol-vavatar`. |
| `THVM_FOL_VQ` | off | `1`: the clausal engine's passive container follows Vampire's `AWPassiveClauseContainer`: the balance age/weight choice, weight without the per-literal `+1`, `nwc` on non-goal clauses only, ties by age then input type, demodulated clauses keep their age ([vampire_trace.md](vampire_trace.md)). Same as `--fol-vq`. |
| `THVM_FOL_LCM` | `0` | Vampire's literal comparison mode under `THVM_FOL_VQ` (`0` standard, `1` predicate: predicate levels by precedence, `2` reverse: also negative literals below positive ones of a predicate) ([vampire_trace.md](vampire_trace.md)). Same as `--fol-lcm`. |
| `THVM_FOL_VGEN` | off | `1` (CLI `--fol-vgen=1`): the clausal engine generates in Vampire's order (`src/fol/vgen.c`): the given's literals reordered as Vampire's selector leaves them, partners in the order of Vampire's substitution trees (`src/fol/vtree.c`), rules in Vampire's order, conclusions laid out and numbered as Vampire builds them, passive ties broken by that number ([vampire_trace.md](vampire_trace.md)). |
| `THVM_FOL_PRC` | off | `1` (CLI `--fol-prc=1`), with `THVM_FOL_VGEN=1`: Vampire's partial redundancy check (`prc=on`): an instance of a clause that a unit resolved or rewrote into a smaller clause is recorded, and later resolutions and superpositions on such instances are skipped (`src/fol/vgen.c`). |
| `THVM_FOL_VPP` | off | `1`: Vampire 5.0.1's preprocessing of the clause set before clausal saturation (`tools/atp_cli/vampire_pp.c`, [vampire_trace.md](vampire_trace.md)) with Vampire's defaults: unused predicate definition removal, function definition elimination (`all`) and equality resolution with deletion; the knobs below override each step. Also turns off the engine's own SInE cone past 512 clauses. Same as `--fol-vpp`. |
| `THVM_FOL_UPDR` | off (`1` under `THVM_FOL_VPP`) | Vampire `updr`: `1` removes the pure predicates, with every clause they occur in, until none is left. Same as `--fol-updr`. |
| `THVM_FOL_FDE` | off (`1` under `THVM_FOL_VPP`) | Vampire `fde`: `1` (`all`) unfolds the function definitions `f(X1..Xn) = t` and removes them, `2` (`unused`) removes the definitions of symbols used nowhere else. Same as `--fol-fde`. |
| `THVM_FOL_INS` | off | Vampire `ins`: `N > 0` names each ground side of weight at least `N` of a negative equality by a fresh `sP` predicate. Same as `--fol-ins`. |
| `THVM_FOL_ERD` | off (`1` under `THVM_FOL_VPP`) | Vampire `erd`: `1` resolves away each input literal `X != t` (`X` not in `t`) by substituting `t` for `X`. Same as `--fol-erd`. |
| `THVM_FOL_VTGT` | off | Vampire `tgt`: `1` (`ground`) or `2` (`full`) defines the goal clauses' compound subterms by fresh `sF` symbols, as Vampire's Twee goal transformation does. Unlike `THVM_FOL_TGT`, the definitions are ordinary axioms. Same as `--fol-vtgt`. |
| `THVM_FOL_SS` | off | Vampire `ss`: SInE selection over the clauses before saturation, `1` (`axioms`) or `2` (`included`). Same as `--fol-ss`. |
| `THVM_FOL_SD` | `0` | Vampire `sd`: the SInE depth limit, `0` unlimited. Same as `--fol-sd`. |
| `THVM_FOL_ST` | `1` | Vampire `st`: the SInE tolerance, `-1` unlimited. Same as `--fol-st`. |
| `THVM_FOL_SGT` | `0` | Vampire `sgt`: the SInE generality threshold. Same as `--fol-sgt`. |
| `THVM_FOL_HYP_GOAL` | 1 | `0`: TPTP `hypothesis` clauses are Vampire's assumptions: in the set of support and SInE seeds, but no goal clauses for `--fol-vq`'s `nwc` and tie order. Same as `--fol-hyp-goal`. |
| `THVM_FOL_FD` | `0` | Forward demodulation mode (`0` all equations, `1` preordered only, `2` off). Same as `--fol-fd`. |
| `THVM_FOL_DRC` | `0` | Demodulation at the top of a side of a positive equation: `0` only when the ordering makes the rule instance smaller than the clause, `1` by encompassment as Vampire's `drc=encompass` (a clause of more than one literal always; a unit when the redex is a proper instance of the rule's left side). Same as `--fol-drc`. |
| `THVM_FOL_DOE` | off | `1`: clausal demodulation rewrites equational literals only, as Vampire's `doe=on`. Same as `--fol-doe`. |
| `THVM_FOL_BS` | `1` | `0`: the clausal engine does no backward subsumption, as Vampire's default `bs=off`. Same as `--fol-bs`. |
| `THVM_FOL_BD` | `0` | Backward demodulation mode (`0` all equations, `1` preordered only, `2` off). Same as `--fol-bd`. |
| `THVM_TFA_AXIOMS` | `0` | TFA arithmetic theory axioms (`0` all, `1` order and successor only, `2` none, ground evaluation only). Same as `--tfa-axioms`. |
| `THVM_TFF_GUARDS` | `0` | TF0 nonmonotonic sort encoding (`0` tag functions, `1` Claessen-Lilliestrom-Smallbone guard predicates, `2` native sort-indexed equality predicates without tags). Same as `--tff-guards`. |
| `THVM_ATP_TYPED_PROOF` | off | `1` lifts clausal TF0 refutations to typed TSTP when the proof's sorts can be recovered. Same as `--typed-proof=1`. |
| `THVM_FOL_AWR` | unset | Age:weight ratio `A:W` of the FOF clausal pre-pass's given-clause choice (`cnf_set_awr`), e.g. `1:1`; overrides `THVM_FOL_AGE_RATIO`. |
| `THVM_ATP_FOF_SUP` | off (the `sup` lane: 2) | The superposition lane: on CNF/FOF input that is not unit equality, the attempts of `FOF_SUP_SCHEDULE` (`tools/atp_cli/fof_split.c`) share the slice wall, then the lane gives up; `2` also gives up at once on Horn input; `3` runs on all inputs including unit equality. |
| `THVM_ATP_FOF_SUP_ONLY` | unset | Run one attempt of the superposition lane by name, with the whole slice; `env` runs one attempt the `THVM_FOL_*` knobs configure. |
| `THVM_ATP_FOF_NM` | `8` | FOF naming threshold (`fof_naming_threshold`, Vampire's `nm`): a disjunction whose distribution would make more clauses than this has subformulas named; `0` distributes, naming only when the clause count blows up. |
| `THVM_ATP_FOF_VNM` | off | `1`: name subformulas as Vampire does (`fol_name_vampire`, `Shell/Naming.cpp`), on the extended NNF before Skolemization and at the `THVM_ATP_FOF_NM` threshold, in place of naming nested equivalences only. |
| `THVM_TPTP_TRACE` | off | In-process TPTP portfolio (`tptp_solve` in `wl/THVMLink/CSource/thvmlink_tptp.c`: `TFindProof` and `bin/tptp_inproc`): print `tptp load` (load seconds, clause count) and one stderr line per lane, `tptp lane NAME START..END setup S steps N r=R`: seconds since the call, the pre-pass setup before its first given clause, given-clause steps, and the lane's result. |
| `THVM_TPTP_LANE` | unset | In-process TPTP portfolio: run the clausal lane of that name (from any in-process lane list) or `fmb` alone over the whole wall and return its status, `Timeout`, or `Error` for an unknown name. |
| `THVM_ATP_FOF_MEPO_LIMIT` | 32 | Cap on ranked input premises for `--fof-sup=1 --fof-sup-only=sup-mepo`, excluding conjectures and symbol-free records. Use `--fof-mepo-limit=N` to set it. |
| `THVM_ATP_FORMULA_SINE_TOLERANCE` | 3 | Relative trigger tolerance for `--fof-sup=1 --fof-sup-only=sup-sine`. Set with `--formula-sine-tolerance`, using `-1` for unlimited tolerance. |
| `THVM_ATP_FORMULA_SINE_DEPTH` | 2 | Propagation waves for `sup-sine`, set with `--formula-sine-depth`. A value of 0 continues to closure. |
| `THVM_ATP_FORMULA_SINE_GENERALITY` | 8 | Unconditional trigger frequency threshold for `sup-sine`, set with `--formula-sine-generality`. |
| `THVM_ATP_FORMULA_SINE_INCLUDED` | off | Keep top-level non-included formulas as SInE seeds and prune only formulas brought in via `include(...)` (Vampire `ss=included`), set with `--formula-sine-included`. |
| `THVM_ATP_FORMULA_SINE_GTG` | 0 | Goal guessing for `sup-sine` (Vampire `gtg`), set with `--formula-sine-gtg`: formulas that look like goals become seeds and hypotheses become candidates. `1` all (exists_sym), `2` exists_top (a top-level existential or negated universal), `3` exists_all (exists_top and exists_sym), `4` exists_sym (a function symbol no other formula uses), `5` position (no seed: Vampire marks the last unit only after reading SMT-LIB). |
| `THVM_FOL_AVATAR` | pre-pass on | AVATAR variable-disjoint component splitting in the FOF clausal pre-pass ([avatar.md](avatar.md)); `0` restores the unsplit calculus exactly, `2` scopes guard spend to input + conjecture-descended clauses. Engine-level states created outside the pre-pass default off. |
| `THVM_FOL_SAC` | off | AVATAR split at activation (`1` defers component splitting from clause generation to clause activation, matching Vampire `-sac on`). Same as `--fol-sac`. |
| `THVM_FOL_COND` | off | Clause condensation in the FOF clausal pre-pass (`cnf_set_cond`): iteratively replaces clauses with strictly shorter subsuming factors, tracing each step as factoring. Same as `--fol-cond`. |
| `THVM_FOL_BCE` | off | First-order blocked clause elimination before saturation (`cnf_set_bce` / `cnf_bce_inputs`): iteratively drops pure-literal and blocked clauses while preserving equisatisfiability. |
| `THVM_FOL_SLSQ` | off | Clausal SInE-level split queue (`cnf_arm_slsq`): `N > 0` splits passive picks into bucket 0 (`csine <= N`) and bucket 1 (`csine > N`), alternating 1:1 (Vampire `slsq`). Same as `--fol-slsq`. |
| `THVM_FOL_TGT` | off | Clausal Twee goal transformation (`1` introduces born-inter-reduced minimal-precedence unit definitions `t = sk_k` for ground compound goal subterms, including native TF0 sort-indexed equality, and folds them bottom-up across loaded clauses; `2` keeps standard symbol precedence for the new constants). Same as `--fol-tgt`. |
| `THVM_FOL_EP` | off | Vampire's equality proxy (`ep`): every equality literal `s = t` of the clausal saturation's input becomes `sQ(s,t)` for a fresh predicate defined by `sQ(X,Y) <=> X = Y`, with reflexivity (`1`, R), symmetry too (`2`, RS) and transitivity too (`3`, RST), but no congruence axioms. Incomplete, so a saturation then answers for nothing. Proofs print the definition and an `equality_proxy_replacement` or `equality_proxy_axiom` step per input. Same as `--fol-ep`. |
| `THVM_PROOFCHECK_WALL` / `_CAP` / `_DEEP` | (impl) | Proof-checker (`--check` / CheckProof) wall, per-step budget cap, and 10x deep-validation mode. |
| `THVM_ATP_GOAL_DRIVE` | off | Refutational goal driver (`--goal-drive`): admit the ground negated goal as an ACTIVE backward condensed-detachment participant, regressing it through the raw ifeq-guarded equations interleaved with completion (`atp_goal_drive_check` in `src/atp/narrow.c`, run from the goal check). Opt-in; a no-op unless the problem carries a detected `ifeq(A,A,B,C)=B` dispatcher. Sound (every closure is a ground instance of R union the dispatcher rules) but does not yet crack the deep '-10' CD gates -- the residual is goal-directed SELECTION quality. |
| `THVM_ATP_GOAL_DRIVE_STRIDE` / `_NODES` / `_DEPTH` / `_CELLS` / `_SIZE` | 100 / 15000 / 12 / 75%-of-heap / 6x-goal | Goal-driver budgets: rule-growth interleave cadence, per-run node cap, iterative-deepening depth cap, bump-heap cell cap, subgoal size ceiling. `THVM_ATP_GOAL_DRIVE_DEBUG` traces per-run variant/fact counts + the decomposed dispatcher rules. |

