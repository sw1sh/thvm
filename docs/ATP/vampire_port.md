# Vampire -> thvm Port Map

What Vampire's option flags resolve to, which ones thvm currently ports,
and where each lives in the source.  Cross-reference for
`Method -> "VampireUEQ"` / `"VampirePortfolio"` / `"VampirePortfolioCompact"`
+ for any future per-theorem tuning against a captured Vampire winning
strategy.

Vampire's flag surface is huge.  This doc only catalogues flags that
have *appeared in a Vampire winning strategy on our NotableTheorems
benchmark* (`tools/baselines/vampire_raw/*.out`) plus the
unit-equational-relevant family.  Saturation strategies that don't
apply to unit-equational reasoning (SAT-driven AVATAR with theory
reasoning, instantiation calculus, etc.) are intentionally out of scope.

Conventions:
* "PORTED" = a user-facing Method suboption in
  `wl/THVMLink/Kernel/ATP/ATP.wl` that round-trips through the C
  engine.
* "INTERNAL" = the C engine has the mechanism but it's reachable only
  via env vars or a sibling preset.
* "GAP" = the trick is not in thvm; the corresponding row is on the
  roadmap.

## Reduction ordering

| Vampire flag | thvm option | thvm C source | Notes |
|---|---|---|---|
| `to=kbo` | `"Ordering" -> "KBO"` | `src/kbo/_.c` | Default in `Waldmeister` preset. |
| `to=lpo` | `"Ordering" -> "LPO"` | `src/lpo/_.c`, `src/lpo/vampire.c` | Default in `VampireUEQ` preset.  The clausal lanes compare with Vampire's own algorithm (`Kernel/LPO.cpp`) under a total precedence. |
| `sp=arity` | `"AutoPrecedence" -> True` | `src/atp/precedence.c::atp_auto_precedence` | Fuchs arity ladder, same direction as Vampire's. |
| `sp=occurrence` | `"AutoPrecedence" -> "Occurrence"` | `src/atp/precedence.c::atp_occurrence_precedence` | Vampire `sp=occurrence` / E `-G InvFreqRank`. |
| `sp=reverse_arity` | GAP | none | Inverted arity ladder.  Worth porting: appeared 10× in winning configs. |
| `sp=reverse_frequency` | `"AutoPrecedence" -> "ReverseFrequency"` | `src/atp/precedence.c::atp_reverse_frequency_precedence` | PORTED (commit 3ba3f8f4).  Probe on 6 stuck NotableTheorems @ TC=60s with LPO+ReverseFrequency+GroundJoin+BackwardDemod+RHSInterreduce+UnfailingCP cracked 0: necessary but not sufficient; needs combination with the still-unported `spb`/`nwc`/`kws` knobs. |
| (explicit) | `"Precedence" -> {...}` | `wl/THVMLink/CSource/thvmlink_atp.c` args[17] -> `LpoConfig.precedence` | Symbol-name list, highest-to-lowest.  Mirrors Waldmeister's `p > q > nand`. |
| (skolems-highest) | `"SkolemHighest" -> True` | same | Ranks goal's ground/skolemized constants above operators. |

## CP selection (heuristic + selection-function)

| Vampire flag | thvm option | thvm C source | Notes |
|---|---|---|---|
| (CASC heuristic) | `"CriticalPairWeight" -> {Add\|Max\|Ord\|Gt\|Mix\|Mix2\|Unif\|Goal}` | `src/atp/cp_weight.c` (`cp_weight_mode`) | Engine default `Gt`; Vampire's analog spans `Mix2`+`Unif`+`Goal` depending on the strategy slot. |
| (random pick) | `"RandomRatio" -> n`, `"RandomSeed" -> u64` | `src/atp/gc.c::thvm_atp_set_random_modulo` / `_random_seed` | Every nth CP selection is a uniform-random queue pick, Vampire's `random_seed=...` cracking ingredient. |
| `nwc=N` (non-unit weighting) | GAP | none | Multiplies non-unit clause weight by N.  Bias toward unit-clause picks.  HIGH-VALUE PORT TARGET. |
| `kws=inv_precedence` | `"KboWeightScheme" -> "InvPrecedence"` | `wl/THVMLink/CSource/thvmlink_atp.c` args[29] | PORTED.  Derives per-symbol KBO weight from AutoPrecedence (weight = `max_prec - prec(sym) + 1`) when SymbolWeights is not provided.  Probe @ TC=60s combining `ReverseFrequency` + `InvPrecedence` + `GroundJoin` + `BackwardDemod` + `RHSInterreduce` + `UnfailingCP` cracked 0/6 of the residual NotableTheorems; needs `nwc=N` + `spb=*` companions for the full Vampire shape. |
| `kws=<scheme>` | `--kws=<scheme>` (CLI), the in-process lane field `kws` | `tools/atp_cli/pr_transforms.c::pr_kws` | PORTED from Kernel/KBO.cpp weightsFromOpts for the completion engine: `const`, `precedence`, `inv-precedence`, `arity`, `inv-arity`, `arity-sq`, `inv-arity-sq`, `frequency`, `inv-frequency`.  `kws=precedence` weighs a symbol by its precedence rank plus one, after `--sym-prec` sets the precedence. |
| `kmz=on` | CLI `--kmz`, standalone `kws-prec-kmz` lane, or clausal `cfg:...,kmz=1` | `tools/atp_cli/pr_transforms.c::pr_kws`, `tools/atp_cli/fof_split.c::fof_kbo_max_zero` | Vampire's rule gives the precedence-maximal function weight 0 when it has positive arity. The maximum is taken over the whole signature, so a symbol preprocessing removed (an unfolded definition) can take the zero and leave every symbol in use with its weight. The scheduled `kws-prec` lane uses the unary restriction. |
| `spb=goal_then_units` | GAP | none | LITERAL selection priority: goal literals first, then units, then others.  Appeared 38× in wins, second-most common spb after `intro`/`goal`. |
| `spb=goal` | `--spb-prec` (CLI) | `src/atp/precedence.c::atp_vampire_precedence_g` | PORTED as the precedence boost Vampire implements (Kernel/Ordering.cpp BoostWrapper: goal symbols outrank the rest, the `sp=` scheme ranking inside each band).  Load-bearing for the `otter-lpo` lane. |
| `sp=arity` / `const_min` / `const_max` / `const_frequency` / `unary_first` / `unary_frequency` / `occurrence` | `--sym-prec=<scheme>` (CLI) | `src/atp/precedence.c::atp_vampire_precedence_g` | PORTED from sortAuxBySymbolPrecedence; tie-break is the label id (the .pr signature is alphabetized, Vampire uses first occurrence). |
| `spb=intro` | GAP | none | "Introduced" literal selection. 14 wins. |
| `lrs_first_time_check(N)` | `"LRS" -> True` (param N hardcoded) | `src/atp/rerank.c::thvm_atp_set_use_lrs` | LRS = Limited Resource Strategy.  N=100 ms first-check appeared in 7 wins; thvm's LRS uses a different cadence. |

## Redundancy filters

| Vampire flag | thvm option | thvm C source | Notes |
|---|---|---|---|
| `fgj=on` (forward ground joinability) | `"GroundJoin" -> True` | `src/atp/ground_join.c::gj_less_in` | Martin-Nipkow/Twee ground-joinability test.  KBO-only currently.  The clausal engine has Vampire's own test, `src/fol/fgj.c` ([vampire_trace.md](vampire_trace.md), "Forward ground joinability"). |
| `fd=preordered` | `--pop-rules-only` (CLI) | `src/atp/rerank.c` pop normalize | Oriented rules only at selection; the generation-time treatment is already oriented-only (WM `-kg r`). |
| `bd=preordered` / `bd=all_1` / `bd=all` | `"BackwardDemod" -> True` | `src/atp/rerank.c::thvm_atp_set_use_bwd_demod` | Backward demodulation = rewrite OLD rules' LHS using a NEW rule.  Vampire `bd=all` = exhaustive; thvm matches the all-variant. |
| `bd=preordered` (strict) | `--bd-preordered` (CLI) | `src/atp/wm_drain.c::thvm_atp_interreduce` | An unorientable new equation interreduces nothing. |
| `sa=lrs` / `sa=otter` simplification set | `--otter` (CLI) | `src/atp/otter.c` | Passive (queued) orientable clauses demodulate before selection; the batch is replayed newest-first (the LIFO-to-FIFO unprocessed order).  Vampire `dis` (DISCOUNT) fails where `lrs`/`ott` solve on RNG027-5. |
| forward demodulation of the generated clause (`SaturationAlgorithm::forwardSimplify` in `doUnprocessedLoop`, SaturationAlgorithm.cpp:1186-1212 at v5.0.1) | `--otter-raw` (CLI) | `src/atp/otter.c`, `src/atp/cp_heap.c` (`AtpState.cp_raw`) | Vampire demodulates the generating inference's conclusion itself, once, against the simplification set as it grows during the batch, and activates the retained clause as it stands.  The Otter replay and the selection normalize start from each CP's raw overlap instead of its push-time treated pair (which hid the raw overlap from the batch's own passive demodulators).  Armed in `otter-lpo` / `otter-lpo-cmin`. |
| backward demodulation under the run's ordering (`BackwardDemodulation.cpp:138` at v5.0.1: every instance checked with `compareUnidirectional`; subterms visited pre-order, `Kernel/TermIterators.cpp:236`) | `--ir-run-order` (CLI) | `src/atp/wm_drain.c::thvm_atp_interreduce` | Interreduction rewrites an older rule's sides by the new rules leftmost-outermost from the root and checks each unorientable-equation instance with the run's ordering.  The FT slice walk it replaces checks those instances with KBO even under `--ord=lpo`. |
| age queue (derivation depth) | `--age-depth` (CLI) | `src/atp/cp_heap.c` FIFO dimension | AgeQueue::lessThan: depth, then weight; age pick first. |
| LRS age+weight limits | `--lrs-age` (CLI) | `src/atp/cp_heap.c::atp_lrs_recompute_horizon` | exceedsAllLimits: prune only CPs beyond both reaches.  The age picks reach `ceil(k / (a + w))` of the `k` predicted selections and the weight picks the rest, each as the k-th smallest key over the whole queue; Vampire simulates the selections over both queues at once (PassiveClauseContainer::updateLimits), so a clause one queue takes is not counted again by the other. |
| `lwlo=on` (lrs_weight_limit_only) | `--lrs-lwlo` (CLI), the in-process lane field `lrs_lwlo` | `src/atp/cp_heap.c::atp_lrs_recompute_horizon` | AWPassiveClauseContainer::setLimitsFromSimulation: the age limit is 0, so a CP is kept only within the weight picks' reach. |
| `lpd=on` (lrs_preemptive_deletes, Vampire's default) | `--lrs-lpd` (CLI), the in-process lane field `lrs_lpd` | `src/atp/cp_heap.c::atp_lrs_preempt`, `src/atp/step.c::sw_form_push_ft_try`, `src/atp/cp_push.c` | Once the limits are active, superposition skips a clause over every limit, from a weight bound before building it or after (Superposition.cpp:215-278, 323-338, 488-492), whatever `lpd`; `lpd` adds the same check on every new clause before forward simplification (SaturationAlgorithm.cpp:910).  Every new unit equation is a superposition, so `--lrs-lpd` ports both, and a Vampire LRS strategy maps to it with either `lpd` value.  A CP whose raw node count exceeds the weight limit is discarded before its treatment: at formation on the flatterm route (the substitution's count, before the pair is built), at push on the Term route.  Only under the symbol-count weight (`CriticalPairWeight` Add), where the raw count bounds the priority from below.  A discarded pair is lost, like a pruned one, so a saturation then claims no model.  `tests/atp/atp_lrs_deletes.sh` checks the three options under the deterministic work clock. |
| `lrd=on` (lrs_retroactive_deletes) | on by default; `--lrs-lrd=0` (CLI), the in-process lane field `lrs_no_lrd` turn it off | `src/atp/cp_heap.c::atp_lrs_recompute_horizon` | ClauseContainer.cpp:83: a tightened limit prunes passive.  Our port always pruned at each recompute; Vampire's default (lrd=off) only gates new clauses, which `--lrs-lpd --lrs-lrd=0` reproduces.  For unit equations Vampire's active-set deletion (allChildrenNecessarilyExceedLimits) never fires: the lower bound of a child's weight is 0. |
| (forward subsumption) | `"ForwardSubsume" -> True` | `src/atp/rerank.c::thvm_atp_set_use_fwd_subsume` | Vampire `--forward_subsumption` analog. |
| `bs=on` / `bs=unit_only` | `"BackwardSubsume" -> True` | `src/atp/rerank.c::thvm_atp_set_use_bwd_subsume` | Vampire `bs=unit_only` analog: drop existing rules subsumed by a new one. |
| `fsr=off` / `fsr=on` | `--fol-fsr=0` / `--fol-fsr=1` | `src/fol/sat.c`, `tools/atp_cli/fof_split.c` | The clausal engine also supports `2` for Discount attempts only. |
| `fde=none` / `fde=unused` | `unfold_defs=0` / `vpp.fde=2` | `tools/atp_cli/vampire_pp.c`, `tools/casc/vstrat.py` | An explicit `fde=unused` selects Vampire-style removal of unused function definitions for that lane. `fde=none` disables the bundled unfolding and pure-predicate pass. |
| `s2a=on` (sine_to_age) | `s2a_formula=1` in a clausal lane | `tools/atp_cli/vampire_pp.c`, `tools/atp_cli/fof_split.c` | Assign input ages from SInE formula levels. |
| `rnwc=on` | `rnwc=1` in a clausal lane with Vampire queues | `src/fol/sat.c::cnf_nwc_goal` | Goal descendants must retain a goal function or constant to keep the goal coefficient. |
| `fdi=N` | `sup=1,vgen=1,fdi=N` in a clausal lane | `src/fol/fdi.c`, `src/fol/vgen.c` | [Function definition introduction](vampire_trace.md#function-definition-introduction) uses a cumulative symbol threshold. |
| `bsr=on` / `bsr=unit_only` | `--fol-bsr=1` / `--fol-bsr=2` | `src/fol/sat.c::cnf_backward_subresolve` | The clausal pass accepts simplifying clauses of up to four literals or only units, respectively. |
| (CP-set interreduce) | `"CPSetInterreduce" -> True` | `src/atp/cp_interreduce.c::atp_cp_set_interreduce` (Waldmeister periodic pass) | Waldmeister-style, NOT a Vampire flag: opt-in everywhere, mirroring the WM CLI `-ki` default (off). |

The standalone in-process lane `kws-prec-lrs` enables preemptive and
weight-only deletion on `kws-prec`, with retroactive deletion on.
Use `bin/tptp_inproc --ueq-lane=kws-prec-lrs --proof PROBLEM.p`.

The standalone `kws-prec-kmz` lane uses the same search settings as
`kws-prec` and applies Vampire's nonconstant rule for zero weight.
Use `bin/tptp_inproc --ueq-lane=kws-prec-kmz --proof PROBLEM.p`.
The clausal strategy decoder maps `kmz=on` to `kmz=1`.

## Axiom-relevance filtering

| Vampire flag | thvm option | thvm C source | Notes |
|---|---|---|---|
| `sine_tolerance=t`, `sine_depth=d`, `sine_generality_threshold=g` | `"AxiomRelevance" -> {"SInE", "SineTolerance" -> t, ...}` | none: the SInE pass is `atpSinePartition` in `wl/THVMLink/Kernel/ATP/ATP_Relevance.wl` | Hoder-Voronkov D-relation + bounded BFS from conjecture symbols.  thvm defaults `t=3`, `d=2`, `g=8` (mirrors Vampire `--sine_tolerance/--sine_depth/--sine_generality_threshold`). |
| `slsql=off` | (no analog) | none | "SAT-solver level sub-query language": Vampire AVATAR config. |

## Inference family (out of scope for UEQ, listed for completeness)

| Vampire flag | thvm | Notes |
|---|---|---|
| `av=off` (AVATAR off) | (n/a: thvm has no SAT-driven splitting) | UEQ-irrelevant; thvm proves Robbins by other means (or doesn't). |
| `ins=N` (instantiation calculus) | GAP | UEQ-irrelevant. |
| `sas=fmb` (finite model builder SAT) | GAP | Saturation strategy switch. |

## Per-strategy mapping

The `tools/baselines/vampire_raw/<theory>__<thm>.out` files list
the winning strategy verbatim.  Three patterns dominate:

1. **`lrs+10_<TC>_to=lpo:sp=arity:spb=goal_then_units:nwc=1:random_seed=...:fgj=on:bd=all_1`**
   * Appears as the McCune `EqualityOfInverses` cracker.
   * Maps to thvm: `"VampireRandom"` preset (LPO + AutoPrecedence + SR=10
     + UnfailingCP + GroundJoin + BackwardDemod + RHSInterreduce +
     RandomRatio 32 + RandomSeed=3681690318 + LRS).
   * **Missing**: `spb=goal_then_units` (literal selection) +
     `nwc=1` (non-unit weight coefficient).
   * Empirical: thvm's `VampireRandom` does NOT crack McCune at 300s
     C-bench wall.  The two missing knobs are the suspected gap.

2. **`fde=unused:to=lpo:sp=reverse_frequency:fgj=on:bd=preordered:fsr=off:rawr=on_7`**
   * Most common winning shape (multiple WolframAxioms entailments).
   * Maps partially: thvm has `to=lpo`, `fgj=on`, `bd=preordered`.
   * **Missing**: `sp=reverse_frequency` (122 wins!) + `rawr=on`
     (random axiom-walk randomization).

3. **`nwc=3:kmz=on:random_seed=...:kws=inv_precedence:bd=preordered_7`**
   * Several `MeredithAxioms/Implies-*` slots.
   * Maps partially: `bd=preordered` + random seed.
   * **Missing**: `kws=inv_precedence` (KBO weight = inverse precedence)
     + `kmz=on` + `nwc=3` (non-unit weight 3x).

4. **`lrs+10_1:1_sil=4000:st=3.0:i=102:sd=2:ss=axioms:sgt=8_0`**
   * The first slot of Vampire 5.0.1's UEQ portfolio
     (`CASC/Schedules.cpp:5219`); it cracks the easy abelian-group and
     Boolean-ring cases in about 5 ms
     (`tools/baselines/compare_vampireueq_vs_vampire.tsv`).
   * Mirrored by the `"VampireUEQDefault"` preset (KBO, age:weight 1:1,
     SInE). `"VampireUEQ"` is modeled on a later, LPO-flavored slot.

   | token | meaning | thvm equivalent |
   |---|---|---|
   | `lrs+10` | the LRS saturation algorithm (`Saturation/LRS.{hpp,cpp}`, extends `Otter`), template +10 | `"LRS" -> True` (queue pruning only, no estimated reachable count) |
   | `_1:1` | age:weight ratio of the passive queue | `"SelectionRatio" -> 2` (one age pick in two) |
   | `sil=4000` | simulated instruction limit, read only by the LRS reachability estimate | `"LRS" -> True` estimates reachability in process CPU time against the slice's wall time (`atp_lrs_recompute_horizon`) |
   | `st=3.0` | `sine_tolerance` | `"AxiomRelevance" -> {"SInE", "SineTolerance" -> 3.0}` (the default) |
   | `i=102` | per-strategy instruction budget | none: thvm splits the wall time among the schedule's entries |
   | `sd=2` | `sine_depth` | `"SineDepth" -> 2` (the default) |
   | `ss=axioms` | SInE selects among axioms only | thvm's SInE always filters axioms only |
   | `sgt=8` | `sine_generality_threshold` | `"SineGenerality" -> 8` (the default) |

## Decoding casc strategy strings: `tools/casc/vstrat.py`

`vampire --mode casc` prints each attempt's strategy before it runs it
(`% lrs+1010_1_sos=on:sac=on:sd=2:ss=axioms_49 on PROBLEM for
(49ds/...)`); the last such line before the SZS status names the winner.
`tools/casc/vstrat.py` decodes one into its fields: the saturation
algorithm (`dis`, `lrs`, `ott`, `fmb`, `z3`), the selection with its sign
(negative reverses the polarity of non-equality literals), the age:weight
ratio (a single `N` is `1:N`, as `vampire --encode` shows), the options as
`short=value` pairs and the time limit in deciseconds. Option names and
defaults come from `tools/casc/vampire_options.tsv`, written by
`vstrat.py options` from `vampire --show_options on
--show_experimental_options on`.

`vstrat.py decode STRATEGY` prints each option with its long name and how
it maps onto the clausal engine (`ok`, `approx`, `same`, `noop`,
`random`, `unsup`); `vstrat.py spec STRATEGY` prints the
in-process lane selector ([env_knobs.md](env_knobs.md)). Clausal strategies
use `cfg:...`. Finite-model strategies use `fmb` with optional start
size, sort adjustment and naming settings. See [finite models](finite_models.md). For clausal strategies `vstrat.py cinit NAME STRATEGY`
prints a `FofPpCfg` initializer. The mapping starts from Vampire's
defaults where they differ from the engine's: `bd=off`, `bs=off`,
`drc=encompass`, `sp=frequency`, a derivation-depth age, and `updr` with
`fde=all` (the engine's `unfold_defs`).

[The optional preset variants](../../tools/casc/vampire_preset_variants.tsv)
keep the six simplification and six goal preprocessing experiments
separate. To run one, set `THVM_TPTP_LANE` to its `lane` field. Three
preset names have both variants. Each variant keeps its own full set
of options and leaves the scheduled preset unchanged.
`tests/atp/atp_inproc_preset_variants.sh` checks all twelve settings
on a problem with an unrelated hypothesis and replays each proof.

`vstrat.py table WINNERS.tsv` counts, for each option value the engine
lacks or only approximates, the problems whose winning strategy sets it,
by category, with the workstream that owns the technique.
`tools/casc/vampire_winners_gap15.tsv` holds the winners on the 1,000
problems Vampire 5.0.1 solves at 15 s and the in-process portfolio does
not (casc mode, `--intent sat` for satisfiable ones; 960 solved in that
run), and `tools/casc/vampire_unsupported.tsv` the table over them.
The unsupported table describes the strategy conversion in that run.
For native support of `fdi` and `rnwc`, see the clausal lane entries
above and [the trace tests](vampire_trace.md). `fdi=N` and `er=filter`
need Vampire's generation order, so a spec with either sets `vgen=1`;
`fdi` is dropped under `sup=off`, where nothing acts on a definition.
A `follow` lane adds no equality resolvents of the input clauses
(`input_eq_resolution=0`), since Vampire builds none.

`vstrat.py cfgc NAME SPEC [THVM_FOL_*=V...]` turns a spec, with the
engine settings a lane carries as fields, into an initializer: the
in-process portfolio's `TPTP_VCASC_LANES` were written that way from the
specs whose runs `tools/casc/fit_inproc.py` picked ([README.md](README.md)).

## Proof steps: Vampire SZS to thvm ProofObject

`TVampireProof` and the `"VampireProcess"` method lift Vampire's SZS
refutation into a `ProofObject` with these correspondences:

| Vampire rule | thvm construct | notes |
|---|---|---|
| `superposition(parent_eq, parent_into)` | `{"CriticalPairLemma", n}` with `Construct`, `Rule`, `MatchingConstruct`, `MatchingRule`, `Subpattern`, `Position` | thvm carries more metadata (the unifier position, the matching rule's orientation) than Vampire's SZS exposes |
| `forward_demodulation(parent_target, parent_eq)` | `{"SubstitutionLemma", n}` with `Input`, `Construct`, `Rule`, `Position`, `Side`, `Source -> "norm"` | a chain of demodulations is a chain of substitution lemmas |
| `reorient_equations(parent)` | the `{"Axiom", n}` or `{"Hypothesis", n}` of the reoriented form | parse time only |
| `forward_subsumption_resolution(parent_target, parent_subsumer)` | `{"Conclusion", n}` with `Source -> "cpl"` | the empty-clause closer |

## High-value port targets (concrete next steps)

Ordered by win-frequency in `vampire_raw/`:

1. ~~**`sp=reverse_frequency` precedence** (122 wins)~~: PORTED
   (commit 3ba3f8f4).  Solo probe on 6 hard cases cracked 0 / 6;
   needs combination with the remaining items below to move the bench.
2. **`spb=goal_then_units` literal selection** (38 wins): at CP
   selection time, pick a clause that contains a goal literal first,
   then units, then others.  Lives next to `thvm_atp_select_cp` in
   `src/atp/cp_heap.c`.
3. ~~**`fd=preordered` + `bd=preordered`**~~: PORTED as
   `--pop-rules-only` + `--bd-preordered`: `preordered` means an
   unorientable equation never demodulates (forward or backward), not a
   performance shortcut.  On RNG027-5 the default WM interreduction let
   commutativity retire `-X+X -> 0` and orphan its children.  The
   decisive companion is the Otter simplification set (`--otter`), see
   the table above.
4. **`nwc=N` non-unit weight coefficient**: multiply non-unit clause
   weight by N in `cp_weight_mode` evaluation.  Bias toward unit-clause
   selection.  Trivial 5-LOC addition.
5. ~~**`kws=inv_precedence` KBO weight scheme**~~: PORTED as
   `"KboWeightScheme" -> "InvPrecedence"`.  Derives weight =
   `max_prec - prec(sym) + 1` when no explicit SymbolWeights set.
   Probe combining with `ReverseFrequency` cracked 0/6 stuck cases @
   TC=60s; needs `nwc=N` companion (Vampire's winning shape uses
   `nwc=3:kws=inv_precedence` together).
6. The clausal implementation has an independent `--fol-fsr` switch.
   The completion interface still exposes `"ForwardSubsume"` for
   forward subsumption.

Each of these is a localized addition in `src/atp/` or
`src/atp/precedence.c` + a small WL surface change in ATP.wl.

## Prover9 (LADR-2026-6A) ports

Prover9-2026 (CASC-J13) is the only prover that solves the whole RNG
Moufang cluster (RNG027-5/7/8/9/10, 028-5/7/8, 029-5/6/7), in 4.5-10s in
`-casc` mode on the dissection pod; every forced portfolio strategy that
solves RNG027-5 and RNG029-5 is LPO with age-heavy selection and the
nest/depth penalties.  Its route differs from Vampire's: the LADR symbol
order ranks the defined operators on top, so the associator/commutator
definitions unfold, and the AC arrangement is normalized by
lex-dependent demodulation.

| Prover9 / LADR | thvm option | thvm C source | Notes |
|---|---|---|---|
| symbol order (`lex_compare_arity_0213`, fewer occurrences greater, `inverse_order`) | `--sym-prec=ladr` | `src/atp/precedence.c` | The `otter-ladr` lane: RNG130-1 in 0.1s.  The multi-order trial (`multi_order_trial`: frequency / reverse frequency / arity / goal-directed, most orientable equations wins) is a GAP. |
| `nest_penalty` / `depth_penalty` (`ladr/weight.c`) | `--nest-penalty` / `--depth-penalty` | `src/atp/cp_weight.c` | Every CP, including the FT-treated route (whose Terms are zero sentinels; its NF spans are scored).  `otter-lpo-cmin` carries 2/2. |
| `max_weight` (default 100, penalized) | `--max-weight=N-1` | `src/atp/cp_heap.c` | With the penalties on, the MaxWeight cap bounds symbol count + penalty (LADR also counts the `=` symbol). |
| `lex_dep_demod` / `_lim` (11) / `_sane` | `--lex-dep-demod=N` | `src/atp/ft_norm.c`, `src/atp/ordered_rewrite.c` | An unorientable equation with equal side sizes and n_l + n_r + 1 <= N demodulates in every normalization, each step gated by the run's ordering (the FT leg compares under LPO). |
| `age_part` / `false_part` / `true_part` / `weight_part` | `--awr=a:w` | `src/atp/cp_heap.c` | Without interpretations `false` = negative clauses (the goal family), `true` = positive ones; the goal is no clause here, so A3 F4 T4 W2 is about `--awr=2`. |
| Otter loop (kept sos clauses demodulate) | `--otter` | `src/atp/otter.c` | The same simplification set as Vampire `sa=otter`. |
| paramodulation into the negated goal (`false` picks) | GAP | none | Prover9 selects goal variants; thvm only normalizes the goal. |

Measured on the cluster (--proof singles, 240s): the ported LADR route
(order + penalties + `--max-weight=99` + `--lex-dep-demod=11`) proves
none of the Moufang members (about 1800 selections with ~450 rules,
where Prover9 needs 170-320 given clauses); without `max_weight` the
unfolded terms reach 1000 symbols and the LPO compares explode.  Open
divergence: align the kept-rule stream against Prover9's given clauses,
content-canonically as for the Vampire alignment, before further ports.

## What is NOT a "Vampire port" but is sometimes confused with one

* **CP-set interreduce** (`CPSetInterreduce`): Waldmeister
  `KPV_KPMengeInterreduzieren`, not a Vampire concept.
* **GoalDirected MNF front**: closer to the Bachmair-Plaisted /
  Lankford "mandatory normal form" front search than to any Vampire
  inference rule.
* **UnfailingCP**: completion-completeness requirement (Bachmair-
  Dershowitz-Plaisted 1989); both Vampire and Waldmeister implement,
  but it's not "a Vampire trick."

## Documentation discipline

When adding a new Vampire-flag port:
1. Add the row to the table above with C source + WL option.
2. Reference the original Vampire paper / `--help` text if non-obvious.
3. If the flag has appeared in `vampire_raw/*.out` winning configs,
   bump its priority in the "high-value targets" list.

Empirically benchmark each port on `tools/baselines/` before
committing: a new option that doesn't move the PROVED count or open
a previously-stuck case should NOT land just for completeness.
