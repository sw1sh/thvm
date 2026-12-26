# thvm CASC strategy: how FindProof proves competition problems

This describes the strategy the `FindProof` CLI (`tools/thvm_atp_cli.c` and
its modules in `tools/atp_cli/`) runs
for the CASC (CADE ATP System Competition) UEQ (Unit EQuality) division and
the day-1 FOF (First-Order Form) lane: the problem pipeline, the concurrent
slice portfolio, the underlying saturation engine, and the proof story.

Recorded standing (2026-07-16 sweep; 240 s wall, pod hardware,
`THVM_ATP_SCHED_MAX_PAR` = slice count; TSVs in
`~/.cache/thvm/casc/pod_results/`):

| corpus | thvm | official winner (120 s StarExec) | Vampire 5.0.1 from source, same pod + wall |
|---|---|---|---|
| CASC-30 UEQ | 281/300 | Vampire 263 | 269 |
| CASC-29 UEQ | 282/300 | Twee 2.4.1 260 | 271 |
| CASC-J12 UEQ | 279/300 | Vampire 4.9 265 | 273 |

FOF: 112/500 of a stratified FEQ+FNE sample at 240 s (84/400 FEQ +
28/100 FNE) through the hybrid clausification pipeline of section 3.1 - a
first measurement, not yet a competitive FOF entry.

## 1. The shape of the problem

A UEQ problem is a set of equations (the axioms) plus one negated
conjecture: a single inequality `s != t` whose two sides are ground after
Skolemization. Proving the theorem means deriving `s = t` from the axioms by
equational reasoning, i.e. refuting `s != t`. The classic engine for this is
**unfailing Knuth-Bendix completion**: orient equations into rewrite rules
under a reduction ordering, generate critical pairs (overlaps) between rules,
normalize them, and keep going until the goal's two sides reduce to a common
normal form. thvm's engine is a byte-faithful port of **Waldmeister** (the
historically dominant UEQ prover) extended with mechanisms borrowed from
**Twee** and **Vampire**.

## 2. The pipeline: from `.p` to a proof

A single `FindProof problem.p` invocation does the following, in order.

### 2.1 Parse + include splicing
`tp_preprocess` strips comments and splices `include('Axioms/...')`
directives through `tp_include_expand` (`tools/atp_cli/tptp_include.c`, shared
with CheckProof's problem loading), resolving them against the problem
directory, `$TPTP`, and the current directory. A selection
`include('F', [n1, ...])` splices only the listed formulas, and includes inside
an included file expand too (up to 8 levels). An unresolvable include, a
selection naming a formula the file lacks, a namespace argument or a malformed
directive stops the run as an input error (exit 2, the reason on stderr), as an
unresolvable include does; under `--schedule` the slices' stderr is silenced and
the portfolio reports GaveUp (Error when every slice hits it).

A problem with `tff(` records (typed first order, TF0) is then translated to
`fof(` text by `tff_erase` (`tools/atp_cli/tff_erase.c`), sound and complete
by monotonicity, and from here on runs as a FOF problem. Arithmetic (TFA) is
evaluated and axiomatized on the way (`tools/atp_cli/tff_arith.c`), sound but
incomplete, so such a problem is never reported satisfiable. Booleans as
terms (TX0: `$o` arguments and variables, formulas as terms, `$ite`, `$let`)
are translated to TF0 first (`tools/atp_cli/tff_fool.c`), with models
preserved both ways. Polymorphism (TF1: type constructors, `!>` types, type
variables, explicit type arguments) is translated to one sort
(`tools/atp_cli/tff_tf1.c`): types become terms, type arguments stay as
leading arguments, and the variables that monotonicity flags get a binary
tag `tag(T, X)`; sound, and never reported satisfiable. Input outside TF0,
TFA, TX0 and TF1 (TX1, polymorphic arithmetic, tuple types) gives up. A
conjecture left with no axiom at all gets one dummy
axiom, so the goal alone decides it.
[typed_first_order.md](typed_first_order.md) has the translation. The FOF
pack's exit-fast probe (section 3.1) counts a `tff(` or `thf(` record as FOF.

A problem with `thf(` records is encoded in TF0 by
`thf_encode` (`tools/atp_cli/thf_read.c` reads it,
`tools/atp_cli/thf_encode.c` encodes it): definitions unfolded, beta-eta
normal form, lambda lifting, one sort and one application symbol per
function type, each constant first-order at the least arity it is applied
with, and functional extensionality per function sort; Booleans in term
position stay TX0. The encoding is sound and incomplete (a higher-order
variable is instantiated only with terms the problem holds, plus a few
comprehension constants in the `thf-comp` lane), so a THF problem is never
reported CounterSatisfiable or Satisfiable. The reader handles rank-one
TH1 through type specialization, and adds typed witness axioms for
choice and definite description. [higher_order.md](higher_order.md)
has the encoding and its soundness argument.

On definition-heavy inputs the in-process portfolio first tries a
[refutation with retained definitions](higher_order.md#first-order-refutations-with-retained-definitions).
The pass may drop higher-order premises. Only a refutation of the
unchanged goal can end the search.

### 2.2 Problem transforms (all in the CLI, before the engine sees anything)
These run on the parsed clause set, each gated so it is a no-op when
inapplicable:

- **Premise selection on the text** (`tp_sine_text`,
  `tools/atp_cli/tptp_sine_text.c`): a knowledge base past what the
  clausifier can label (each symbol takes an 18-bit term label, about 150k
  symbols) or past what a solve may allocate (1 GB) is cut down before any
  formula is parsed. OpenCyc's `CSR002+4.ax` (74 MB, 540k formulas, 358k
  symbols) and `CSR002+5.ax` (477 MB, 3.3M formulas) are the cases. Each
  record's symbols are read off its text in one pass, the records whose
  role is not one of Vampire's axiom roles (axiom, plain, definition) seed
  SInE (`Shell/SineUtils.cpp`), and of the tolerances 1, 1.5, 2, 3 and 5
  and the depths the selection keeps the largest that holds at most 30,000
  records. An include file of 64 MB or more is never copied into the
  problem text; the selection reads it where it was loaded. The 1 GB
  holds for the whole solve, not for a lane, so a lane gives back what it
  allocated when it ends (`tests/atp/lane_memory.sh`). The lanes then
  run on the selected records as on any problem. Without a non-axiom
  record there is nothing to select from: the text goes on whole, each
  deferred include body back where its include stood (`tp_splice_huge`),
  and a signature past the label range then gives up in the clausifier
  (ResourceOut).
- **SInE axiom selection** (`tp_sine_select`): for oversized knowledge bases
  (CSR family, 8k+ clauses) goal-directed relevance pruning cuts the problem
  to the reachable slice before the capacity checks. The trigger discipline
  is Vampire-shaped: a symbol triggers an axiom when its occurrence count is
  within tolerance of the axiom's least-general symbol, with a generality
  threshold and a rare-symbol cap (`THVM_ATP_SINE_TOL` /
  `THVM_ATP_SINE_GT` / `THVM_ATP_SINE_RC` override; `THVM_ATP_SINE=0`
  disables).
- **FOF / non-unit CNF front end** (`--fof`, default on): clausify and
  encode into unit equations - section 3.1.
- **Unused predicate definitions** (`fof_drop_unused_defs_ueq`,
  `tools/atp_cli/fof_split.c`): a definition `![X..]: (p(X..) <=> F)` of a
  predicate no other formula uses goes (Vampire's `updr`,
  `Shell/PredicateDefinition.cpp`; removing one can leave another unused)
  when what is left clausifies to unit equations only. The definition is a
  conservative extension, so a proof or a saturation of the rest answers for
  the problem. A clause set of unit equations, from a FOF or CNF problem as
  from a THF one, runs the in-process unit-equality portfolio
  (`tools/atp_cli/tptp_portfolio.c`), which proves KLE100+1 from the
  Kleene algebra axioms once `leq`'s definition is gone, and REL024+2.
  An explicit clausal lane can set `updr_off=1` to keep both halves of
  predicate definitions, unused definitions and pure predicates through
  loading and clausal preprocessing. This setting conflicts with
  `vpp.updr=1`. The finite-model builder keeps its own predicate cache.
  Function elimination remains independent. With `unfold_defs=0`, use
  `vpp.fde=0` to keep definitions, `1` to unfold eligible definitions
  and `2` to remove only unused ones. The decoder maps `fde=none` with
  default predicate processing to `vpp.updr=1` and keeps functions.
- **Equality resolution with deletion** (`fof_erd_inputs`,
  `tools/atp_cli/fof_split.c`) replaces an input clause `X != t | C` with
  the equivalent `C{X->t}` when `X` does not occur in `t`. It repeats
  while the clause has at least two literals. The proof cites the
  clausified record in an `equality_resolution_with_deletion` step.
  This load-time pass is on by default. An explicit `cfg:erd_off=1`
  skips it and conflicts with a second pass via `vpp.erd=1`. A lane
  that gives up restores its phase input and proof records. The clausal
  strategy decoder maps Vampire `erd=off` to this setting and keeps
  `der=0`. Raw configurations can select destructive equality resolution
  during search independently. The default input pass runs earlier
  than Vampire's `Shell/EqResWithDeletion.cpp` and leaves units to search.
- **Equality proxy** (`FofPpCfg.ep`, `fof_ep_replace`,
  `tools/atp_cli/fof_split.c`): a lane with `ep` set writes each equality
  literal `s = t` of its input as `sQ(s,t)` for a fresh predicate, with
  reflexivity (`ep=1`, R), symmetry (`2`, RS) and transitivity (`3`, RST)
  axioms, and under `4` (RSTC) the congruence axioms of every function and
  predicate of the kept clauses but general splitting's, in Vampire's order
  (`fof_ep_congruences`; Vampire's `ep`, `Shell/EqualityProxyMono.cpp`;
  `THVM_FOL_EP` in the CLI). The replaced clauses follow from the inputs
  and the definition `sQ(X,Y) <=> X = Y`, so a refutation answers for the
  problem; a saturation is not reported, and the lane claims no model.
  The in-process decoder maps `ep=R`, `ep=RS`, `ep=RST` and `ep=RSTC` to
  `cfg:ep=1` to `4` for clausal lanes. Zero keeps the default off.
  Typed input has an equality per sort, and each gets a proxy of its own in
  the order the clauses first use them, the axioms of a sort together
  (Vampire's `Shell/EqualityProxy.cpp`). With arithmetic the proof shows each
  proxy as the equation it stands for: the replaced clauses are then the
  input's own, and the axioms are `theory_tautology_sat_conflict` steps that
  cite `theory(equality)`. The congruence axioms know no
  argument sorts, so `4` stays off when an equality is sort-indexed.
  A proof prints each definition used, an `equality_proxy_replacement` step
  per replaced input and proxy, and an `equality_proxy_axiom` step per axiom. When
  preprocessing rewrites an input, the proof first derives the rewritten
  clause from its sources. Missing provenance prevents proxy proof output.
  CheckProof confirms a replacement by mapping `sQ` back to `=`
  (`pc_ep_replacement_matches`, `tools/proof_check.c`).
  Strict replay checks each proxy axiom against one cited closed binary
  equality definition. It accepts reflexivity, symmetry and transitivity
  up to variable renaming and literal order. A different schema or an
  absent definition stays unverified even with external ATP enabled.
- **Pure predicate cascade** (`fof_updr`, `tools/atp_cli/fof_split.c`):
  every clausal lane drops, from the clauses it keeps, each clause with a
  predicate that occurs there with one polarity only, until no such
  predicate is left (Vampire's default `updr`,
  `Shell/PredicateDefinition.cpp`, here over clauses). Each dropped clause
  holds a literal of a predicate that was pure when it went, so the rest is
  satisfiable exactly when the whole set is, and a saturation of the rest
  still answers. The finite model builder reads the cascade over the whole
  clause set (`g_fof_updr`) and fixes each removed predicate to the
  constant of its polarity (`fof_updr_constants`, called from
  `fmb_scan_pure` in `tools/atp_cli/fmb.c`), then checks the model as for
  any other pure predicate.
- **Predicate definitions by polarity** (`fof_pd_records`,
  `tools/atp_cli/fof_split.c`): before clausification, a definition
  `![X..]: (p(X..) <=> F)` (the literal may be `~p(X..)`, on either side)
  whose predicate occurs under no other equivalence and elsewhere with one
  polarity only keeps the half that polarity uses, `F => p` when `p` occurs
  only negatively and `p => F` when only positively, and goes when `p`
  occurs nowhere else. The body then counts with the half's polarity, which
  can free its own predicates in turn (Vampire's default `updr`,
  `Shell/PredicateDefinition.cpp`, `eliminatePredicateDefinition`). The
  given-clause lanes clausify the kept half alone: PUZ077+1 gives 203
  clauses and no Skolem function, as Vampire does, where both halves gave
  884 clauses and 73 Skolem functions of up to 2 arguments. The kept half
  follows from the definition, and a model of the rest extends to `p` by
  `p := F`, so a saturation still answers. Every other consumer (the finite
  model builder, the SAT and EPR lanes, the equational encoding) reads the
  other half too, so its clause set says what the input says. A proof
  prints the kept half as an `unused_predicate_definition_removal` step
  from the definition (the other half, when a proof uses it, as a record of
  its own with the same step); CheckProof confirms that the conclusion is
  one half of the parent's equivalence (`pc_definition_half`,
  `tools/proof_check.c`). The halves' proofs also brought two CheckProof
  paths: a `skolemisation` that declares no symbol is replayed and its
  matrix compared whatever the order of its binders
  (`pc_prenex_step_matches`), and a clause of a record's CNF matches up to
  literal order and variable renaming (`pc_clause_variant`).
- **Function definition unfolding in one lane** (`FofPpCfg.fde`,
  `tools/atp_cli/fof_split.c`): the `vamp-sx-thf` lane rewrites each
  non-recursive function definition `f(X..) = t` into the other input
  clauses before saturation (`cnf_unfold_definitions`, `src/fol/sat.c`;
  Vampire's default `fde=all`), without the rest of `unfold_defs`. Run in
  every lane it loses more than it gains, so only this lane has it.
- **Naming nested equivalences** (`fol_name_iff`, `src/fol/cnf.c`): when
  the negation normal form of a record would hold more than 2^16 atoms
  (each `p <=> q` holds `p` and `q` twice), every operand of an
  equivalence that is no literal and would hold more than 4 atoms becomes a
  fresh atom `def<n>(X..)` over its free variables, innermost first,
  defined by `![X..] : (def<n>(X..) <=> G)`, which is clausified as a
  formula of its own. SYN007+1.014 nests 27 equivalences, whose normal form
  ran out of term heap; named, it is 160 clauses. A proof prints each
  definition as `introduced(definition, [new_symbols(naming, [def<n>])])`
  and the record with its operands named as a `definition_folding` step
  that cites them; CheckProof confirms that step by unfolding the names
  (`pc_fold_matches`, `tools/proof_check.c`).
- **Vampire's naming** (`fol_name_vampire`, `src/fol/cnf.c`;
  `THVM_ATP_FOF_VNM=1`): names subformulas as Vampire's `Shell/Naming.cpp`
  does, on the extended NNF (`fol_ennf`: negations on atoms, equivalences
  kept, a negated one an exclusive or) and before Skolemization, at the
  naming threshold `nm` (`THVM_ATP_FOF_NM`, 8). Bottom-up, each subformula
  counts the clauses its CNF would have, as it stands and, under an
  equivalence, negated; a conjunction that is not on top, a disjunction or
  an equivalence whose count reaches `nm + 1` has its largest argument
  replaced by a fresh atom `def<n>(X..)` over the argument's free
  variables. Outside equivalences every ENNF position is positive, so the
  clause set takes only `def<n>(X..) => G` there, and a definition's
  existentials Skolemize over its own variables. ITP021+4 names 1086
  subformulas this way, against Vampire's 1104 `sP` names. A proof prints
  the record's ENNF (`ennf_transformation`), each definition as the
  equivalence it is (`introduced(definition, [new_symbols(naming,
  [def<n>])])`), the record folded into the names (`definition_folding`),
  and the half a one-way definition keeps (`definition_half`). CheckProof recomputes the ENNF
  (`pc_ennf_step_matches`) and confirms the half (`pc_definition_half`).
  It is off by default: across the in-process lanes, which were tuned
  with the equivalence naming, it loses more problems than it gains.
- **Vampire's NewCNF** (`fol_name_newcnf`, `src/fol/cnf.c`;
  `THVM_ATP_FOF_VNM=2`, Vampire's `newcnf=on`): replays `Shell/NewCNF.cpp`
  on the ENNF to find the names. Its generalized clauses hold formulas and
  literals; a queue takes the formulas first come, first served, and
  expands each into the clauses it occurs in (a disjunction where it occurs
  positively extends its clause, else splits it into one clause per
  argument; an equivalence or exclusive or makes two per occurrence), with
  duplicate literals dropped and tautologies deleted. A formula that occurs
  in more than `nm` live clauses (`nm > 1`) is named instead: one way when
  every occurrence has one sign, both when the signs mix. The names found
  this way are folded into the ENNF and clausified through the same proof
  chain as Vampire's naming; a name's half follows the polarities its
  formula takes in the replay and under the names that contain it, both
  under an equivalence, so the clause set keeps every direction a model
  needs. Skolemization shares one Skolem function across copies of a named
  formula. The replay treats `$true` and `$false` as atoms and simplifies
  them during clause extraction. Both Vampire modes take exclusive or to
  `(p | q) & (~p | ~q)` in NNF (`fol_nnf_vampire`, `Shell/NNF.cpp`).
  This avoids the Skolem variants that distributing `(p & ~q) | (~p & q)`
  can generate when its arguments contain quantifiers. SYN076+1 goes
  from 178 clauses to 22 in the saved replay.
  CheckProof accepts either form of the step (`pc_nnf_step_matches`).
- **Naming replay refinements** (`THVM_ATP_FOF_NAMING_REPLAY=1`) reverse
  the parsed conjunction and disjunction order before extended NNF, as
  in Vampire. Naming folds truth constants before counting clauses and
  uses the iterative counts for an equivalence with one side named.
  NewCNF drops generalized clauses made true by a constant and removes
  false literals as it expands. CheckProof replays the reordered and
  constant-folded extended normal forms against the source formula.
  `tests/atp/atp_inproc_vstrat_clausifier.sh` checks both orderings
  and the stage at which each clausifier handles a truth constant.
  `tests/atp/atp_inproc_naming_ages.sh` also checks the ages of
  definitions when the named axiom comes first or last.
- **A lane's clausifier** (`FofPpCfg.cnf`, `.nm`; `cnf=2` Vampire's
  naming, `cnf=3` NewCNF, `cnf=1` definitional CNF): the in-process
  solver ordinarily loads the problem once per phase. A lane with its own
  settings reloads the problem before search and restores the phase input
  if it gives up; so does a lane whose input passes differ (`erd_off`,
  `updr_off`). The reload reads a copy of the input kept for every
  untyped first-order problem, clausal ones included, under 512 KiB,
  together with which of its records came from an include, which Vampire's
  `sos=included` and SInE over included formulas read.
  An isolated lane applies its own settings on the initial
  load. `THVM_TPTP_LANE=sup-newcnf` runs the NewCNF strategy with `nm=6`.
  For a first-order clausal strategy, `tools/casc/vstrat.py` emits both
  settings when either is explicit. `nm` alone selects classic Vampire
  naming. `newcnf=on` selects NewCNF and `newcnf=off` selects classic
  naming. The threshold defaults to 8 in these modes. Zero disables
  optional naming and thresholds 2 through 32767 are supported. With
  both settings omitted, the lane retains the phase clausifier. The
  dedicated finite-model lane does not apply these overrides. Clausal
  input reads the same under every clausifier, so there a lane keeps the
  phase's clauses.
- **Vampire's clausifier in Vampire's order** (`cnf=4` its naming, `cnf=5`
  its NewCNF; `tools/atp_cli/fof_lane.c`, with `vorder=2`): the lane
  clausifies the parsed formulas itself, without a reload, in the order of
  Vampire's `Shell/Preprocess.cpp`, and drops its clauses when it ends. See
  [the lane's own clauses](vampire_trace.md#the-lanes-own-clauses).
- **Wide-functor currying** (`tp_curry_wide`, `--curry`): an n-ary
  functor with arity > 8 (e.g. TOP052's `tuple/16`) is decomposed into nested
  binary `ap2` applications so the arity-8 flatterm reader can load it. Sound
  bijective re-encoding.
- **Definition unfolding** (`tp_def_unfold`, `--def-unfold`): a pure function
  definition `f(X..) = t` is replaced everywhere and the axiom dropped
  (Vampire's `definition_unfolding`). `=2` means give up immediately when no
  definition exists (the exit-fast slice discipline).
- **Existential-goal equals encoding** (`tp_equals_goal`, `--equals-goal`): a
  Twee `addNarrowing`-style encoding of a non-ground goal via eq/true/false,
  for the existential family (COL009-1).
- **Critical-goal queue narrowing** (`--narrow-queue`): best-first
  goal-descendant narrowing lane for existential goals (the Waldmeister
  `PM_Existenzziele` / GKC `query_preference=1` shape); complementary to the
  equals encoding on the same family.
- **Encoded-Horn release** (`--horn`, `--horn-cd`, `--horn-back`): the
  condensed-detachment (LCL) problems are encoded Horn clauses; these run
  forward chaining, goal-directed backward CD with iterative-deepening DFS,
  and generalization-subsumption under Otter-style max-weight discipline.
- **Goal transformation** (`--tgt`): name compound subterms of the negated
  conjecture with fresh minimal symbols, bottom-up (Vampire
  `twee_goal_transformation`; `1` full, `2` ground-only, `3` also names
  axiom subterms, Vampire's `gtg=all`).
- **Canonical input presentation** (`tp_canon_input`, `--canon-input`, default
  ON): orient every axiom heavy-side-left (by KBO weight, ties by canonical
  clause text under first-occurrence variable renaming) and stable-sort the
  clauses. This makes the emitted `.pr` **presentation-invariant** - the same
  theory presented three different ways (TPTP release variations) emits
  byte-identical input. It is score-neutral in aggregate but flips individual
  problems both ways, which is why the schedule carries `--canon-input=0`
  recovery slices.

Engine-side (not clause-set) transforms ride along as flags: `--ifeq-guard`
(guard-aware CP selection on ifeq-encoded problems, with `--ifeq-penalty`),
`--ifeq-strip` (formation-time resolved-guard stripping for the
LazyNormalize raw class), and the opt-in `--goal-narrow` ground
congruence-closure + goal-cone e-matching endgame (`src/atp/goal_narrow.c`).

### 2.3 `.pr` emission
`tp_emit_pr` serializes the transformed problem into the Waldmeister `.pr`
format (weights, precedence, ORDERING section, equations, goal). The engine's
`.pr` ingestion path is byte-identical to the WL bench, so a CLI run with a
given knob set reproduces a bench run exactly.

## 3. The portfolio: concurrent slices

For unit equality in clausal normal form, `FindProof --schedule` uses the
[C portfolio](README.md#parallel-unit-equality). Its worker count comes
from `--cores=N` or `THVM_ATP_SCHED_MAX_PAR` (default 5). A single worker
runs directly in the parent. The StarExec run script sets the environment
variable to the node's core count.

For the other divisions and the diagnostic modes listed below, the general
schedule uses the `SCHEDULE[]` table in `tools/atp_cli/main.c`. Each
concurrent slice runs a full FindProof invocation with its own flags
and process group. Each gets the remaining wall budget. Slices with
inapplicable input exit early and release their slot. The first decision
wins and the parent stops the remaining groups.

The main slices, and what each is for (`FindProof --list-lanes=flags` prints
every slice with its flags):

| slice | flags (essence) | targets |
|---|---|---|
| `wm` | the Waldmeister preset | the strongest general UEQ solver; most problems |
| `equals` | `--equals-goal=2` | existential goals (COL009-1); exits fast otherwise |
| `narrowq` | `--narrow-queue=2` | existential goals via goal-descendant narrowing (COL011-1); complementary to `equals` |
| `horn-cd` / `horn-back` | `--horn-cd=2` / `--horn-back=2` | condensed detachment, forward and backward (encoded-Horn LCL family) |
| `fof-*` (16 slices) | `--fof-slice=2` + one front-end lever | the FOF portfolio pack - section 3.1 |
| `thf-comp` | `--fof-slice=2 --thf-comprehension=2` | higher-order (TH0) problems whose witness is a lambda term the problem does not hold: the encoding with comprehension constants ([higher_order.md](higher_order.md)); exits fast on input without `thf(` records |
| `full-ac` | `--full-ac=2` | off: commented out of `SCHEDULE[]`, since the sound AC lane recovers nothing (section 5) |
| `unfold` | `--def-unfold=2` + the flatten dressing | pure function definitions: unfolded + flattened, COL002-5's 6-superposition proof surfaces in 0.02 s under any presentation (verified 2026-07-16) |
| `unfold-tgt` | `--def-unfold=2 --tgt=1 --preset=none --horn=0` | definition-heavy conjectures where neither transform alone reaches the proof: KLE122-10 in 6.7 s (verified 2026-07-16; Vampire's official time 44.4 s) |
| `flatten` | `--flatten-goal --lazy-ground-join --backward-subsume --backward-demod --auto-max-weight=6 --max-weight-slope=1` | deep-goal UEQ completion stalls on (COL060, GRP167) |
| `flatten-bare` | `--flatten-goal --horn=0` | wall-edge flatten proofs the dressed extras push over the limit (ALG212-10) |
| `twee` | `--simpler-join --flatten-goal --lazy-ground-join --backward-subsume --backward-demod --cp-weight=8 --w2-modulo=0 --orphan-murder=0 --cp-set-interreduce --cp-set-ir-budget=5` | the Twee-native completion regime (lattice/group residuals: LAT149, GRP177/706/753/766) |
| `mnf-gj-amw` | `--mnf --ground-join --connectedness --auto-max-weight=6 --max-weight-slope=1` | goal-directed MNF front + ground join |
| `encompass` | `--encompass-demod --max-steps=5000000` | AC/comm-heavy families that drown in variants (MVA003, LAT163) |
| `bare` | `--preset=none --horn=0` | WM-preset-divergent problems (BOO014 ifeq-encoded) |
| `ifeq` | `--ifeq-guard=2 --flatten-goal --goal-subterm --preset=none --horn=0` | guard-aware CP selection on the ifeq-encoded '-10' family; exits fast otherwise |
| `tgt` | `--tgt=1 --preset=none --horn=0` | goal-subterm naming (SYN615-10) |
| `twee-raw`, `bare-raw`, `flatten-bare-raw` | `--canon-input=0` variants | recover problems whose ORIGINAL presentation the canonical form loses (LAT149-1, BOO015-10) |
| `wm-gj`, `lazy-gj`, `bare-gj` | ground-join backups | launch only when an early slice exits |
| `sup` | `--fof-sup=1` | CNF/FOF input: clausal superposition attempts sharing the slice (section 3.1); exits fast on unit-equality input. Last: on one core the lanes after the fitted list each take all the wall left, and this one does not exit early |
| `fmb` | `--fmb-slice=2` | the finite model builder alone over its wall, any input (section 3.2); launched first, in a slot of a tenth of the wall (1 to 15 s), not from its place in the table; second in the one-core lists (section 3.3) |

Every UEQ-tuned slice also carries `--fof-sat=0` (see the pre-pass dedup note
in section 3.1). The portfolio is the design: no single strategy proves the
whole corpus, so diverse selection/ordering/redundancy regimes race, and each
problem is won by whichever regime fits it.

### 3.1 The FOF pack (`--fof-slice=2` slices)

On `fof(` (or non-unit CNF) input the front end (`--fof`, default on)
clausifies (`src/fol/cnf.c`: NNF, skolemization, distribution up to
`--fof-distrib`, Tseitin past it) and encodes the clause set into unit
equations: Horn clauses via the '-10' `ifeq` scheme, non-Horn clauses via a
sound-but-incomplete or/eq reification (`--fof-or`; `0` restores the
Horn-only give-up, `2` eq-reifies predicate atoms too). Before the equational
lanes run, a bounded clausal-saturation pre-pass (`fof_clausal_prepass` in
`tools/atp_cli/fof_split.c`, stepping the clausal engine of `src/fol/sat.c`) races resolution/superposition on the clausal form for up to
60% of the remaining wall (step budget `--fof-sat`).

**The superposition lane (`sup`, `--fof-sup=1`).** This lane runs the
clausal engine the way Vampire runs a CNF/FOF problem, before any equational
encoding: the attempts of `FOF_SUP_SCHEDULE` (`tools/atp_cli/fof_split.c`)
share the slice's wall in proportion to their weights. An attempt without
AVATAR whose passive set empties answers Satisfiable / CounterSatisfiable
([saturation.md](saturation.md)); otherwise the lane gives up when the last
one ends. Unit-equality input gives up at once (`sup slice:
unit-equality input`); `--fof-sup=2` also skips Horn input (`sup slice: Horn
input`). In the one-core process list `SEQ_REST` the lane gets 12 s at a
120 s wall (section 3.3). Every attempt turns on three engine modes of
`src/fol/sat.c` that the pre-pass leaves off by default:

- **The superposition calculus** (`--fol-sup`): an equality literal lies
  below every predicate literal and equality literals compare by the
  multiset of their sides (a negative one counting each side twice), so
  maximality follows the calculus instead of comparing bare atoms;
  factoring, equality resolution and equality factoring fire only on
  eligible literals, and superposition only into the side of an equation
  that is not smaller.
- **The Discount loop** (`--fol-discount`): only active clauses simplify. A
  derived clause meets the active set alone; the given clause is re-checked
  as it activates and then subsumes and demodulates the active set
  backward. The Otter loop's forward and backward passes over every stored
  clause dominated the run: GEO063-3 went from about 1k to 10k steps in
  10 s.
- **The age:weight ratio** (`--fol-awr=A:W`): Vampire's `awr`.

Demodulation in every clausal run now uses each unit equation in the
directions the ordering allows (left to right, right to left, or both
checked per instance when unorientable); before, only the left-to-right
direction was tried, and a variable left side was tried everywhere and
always failed the ordering check. Forward demodulation indexes each rule
by its left-hand root symbol and, when available, the position and root
symbol of its first concrete argument. A subtree symbol mask filters each
matching bucket before matching and ordering. The smallest eligible rule
slot across all buckets and positions still wins each round.

Subsumption first collects, for each
literal of the subsumer, the target literals it matches on its own, fails
when one has none, and backtracks over the literals with the fewest
candidates first (SYN488-1: twice the steps per second). A derived clause
drops repeated literals (an equation either way round) before the
tautology and subsumption filters.

| attempt | selection | precedence | age:weight | AVATAR | weight |
|---|---|---|---|---|---|
| `sup-av-max` | none | frequency | 1:4 | on | 0.10 |
| `sup-av` | first negative | label order | 1:1 | on | 0.10 |
| `sup-av-goal` | largest negative | frequency, conjecture symbols first | 1:5 | on | 0.08 |
| `sup-goal` | largest negative | frequency, conjecture symbols first | 1:5, conjecture tier | off | 0.08 |

The attempts came from 20 s single-attempt runs on the 28 non-Horn problems
that Vampire 5.0.1 proves in under 1.3 s while every FindProof lane gave up
at 120 s. AVATAR decides the propositional-heavy shapes (SWC028-1 0.0 s,
SYN645-1 0.2 s, SYN488-1 2.1-6.6 s, SYN485-1 1.1-14.5 s across the
attempts); `sup-av-max` alone proves SEU026+1 (2.6 s), `sup-goal` alone
LCL504+1 (27 s, past its share at a 120 s wall). Those times are from the
256-guard AVATAR-lite layer. On the guard layer of [avatar.md](avatar.md),
in 30 s runs of the whole lane on one core, the lane takes SYN485-1 in
0.03 s (1.6 s before), SYN488-1 in 0.04 s (5.3 s), SEU026+1 in 0.07 s
(0.2 s), SWC279+1 in 0.02 s (a give-up) and GEO063-3 in 11.3 s (10.2 s).
`--fof-sup-only=NAME`
runs one attempt with the whole slice, and `--fof-sup-only=env` one the
`--fol-*` knobs configure, for tuning; `vamp`, `tfa` (the Vampire `tha=off`
slices for arithmetic, `FOF_SUP_TFA_NOAX`), `tfa-ax2` and `tfa-nat` (the
TFA stage lists of [typed_first_order.md](typed_first_order.md)) and `epr`
run a whole list with its shares. The rest of the list (large SInE
cones of 5k-50k clauses, and runs that fill the term heap with a million
passive clauses in 10 s) needs what Vampire has and this engine lacks:
the limited-resource strategy tuned to the run and a faster inner loop.

Forward subsumption resolution uses active clauses to simplify a newly
derived clause before splitting and again at selection. One substitution
must match the active clause's literals into
distinct target literals, with one complementary pair. The result removes
the target literal in that pair. The proof records both parents in a
resolution step. An AVATAR side clause can simplify only when the target's
assumptions contain the side clause's assumptions. Use `--fol-fsr=1` for
all clausal attempts or `--fol-fsr=2` for Discount attempts.
The simplification rule is described in
[SAT-Based Subsumption Resolution](https://arxiv.org/abs/2401.17832).

Backward subsumption resolution shortens stored clauses using a new
clause. The ordinary pass (`--fol-bsr=1`) considers simplifying clauses
with up to four literals. Vampire's `bsr=unit_only` decodes to `bsr=2`
in an explicit lane, or `--fol-bsr=2` on the command line. Only the
simplifying clause must be a unit. The target may have several literals.
This filter leaves ordinary backward subsumption independent.

Run the opt-in formula-level SInE attempt with `FindProof --fof-sup=1 --fof-sup-only=sup-sine
--wall=20 problem.p`. The selector counts symbol occurrences per formula
before clausification. For TF1 and TX1 it counts symbols before type
erasure. It defaults to tolerance 3, depth 2, and generality 8 and passes
every clause of a selected formula to superposition. The SInE and MePo
attempts seed equality resolution on negative equations with matching
function heads as they load the clauses. This can derive reflexive
instances while their variables are still shared across the clause.
Each derived clause cites its source with `equality_resolution` in the
proof. With `--proof --verbose`, the trace lists the selected input
records.

In the one-core process lists (the fitted sequence, then `SCHEDULE[]` with `sup` last), the
engine and the lane prove 9 of the 28 at 120 s, none before: GEO063-3,
SEU026+1, SEU427+1, SWC028-1, SWC279+1, SWV030+1, SYN485-1, SYN488-1 and
SYN645-1. The lane itself wins SYN488-1; the others fall to lanes that step
the same engine (`tgt-fold`, `fof-best`). On a sample of 300 CNF and FOF
problems (TPTP 10.0.0, status Unsatisfiable or Theorem, rating below 1) at
60 s it proves 129 against 114 before (16 gained, one lost), 52 of the
proofs VerifiedGood under `--check` against 36. On TypeTheory's corpus the
tff/realistic count is flat (122, three gained and three lost), and the tfa
gap list loses two net (51 to 49): proofs that `wm` found after 35 s, which
the lane's 12 s slot pushes past a 60 s wall. The sequence was fitted
before the lane existed; a refit over every lane is the remedy.

**Walls and clocks.** Every front-end stage - clausification, the
one-element gate, the encoding, the pre-pass (inside a step too), the Horn
release, axiom selection, the transforms - gives up at process start +
`--wall`, and an alarm a second later stops whatever does not poll; the
schedule parent stops its slices half a second before the wall and prints its
status (a slice that already printed a decision wins with it). The budgets
that steer the search rather than end the run - the Horn release's 2.5 s and
its fractions of the wall, the pre-pass guard and its LRS estimate - read the
work clock (`--work-clock`: process CPU by default, the instruction count
under `instr`), so a loaded machine does the same work for them: exactly
under `instr` (GEO535+1's release keeps 59997 units at any load), nearly on
the CPU clock (64.1k units idle, 56.1k beside 16 or 32 spinning loops, where
the wall clock gave 63k, 42k and 23k); the wall stays the hard stop. A CPU or
instruction clock read is a syscall (~1 us and ~4.5 us on the reference
pods), so the hot loops poll the wall clock and read the work clock sparingly. The clausification walkers keep their work on heap
stacks and take any formula depth (the QBF-derived HWV06x records are 100k+
levels deep).

Every UEQ slice used to run that identical front end and differ only in
engine knobs the pre-pass never reads - measured on a 56-problem stratified
FEQ+FNE sample at 60 s, the dominant failure class (26/56 Timeout) was one
strategy racing itself. The FOF pack varies the levers that DO matter for the
front end; each slice exits immediately on non-`fof(` input (raw-text probe
`tp_input_is_fof`, the `equals`/`horn-cd` `=2` discipline), so on the UEQ
corpus the pack costs one fork + read per slice.

| slice | flags | front-end lever |
|---|---|---|
| `fof-fifo` | `--fol-age-ratio=1` | pre-pass given-clause selection: pure FIFO fairness |
| `fof-best` | `--fol-age-ratio=0` | pure best-first (no age interleave; default is a 5-to-1 interleave) |
| `fof-flat` | `--fol-goal-tier=0` | drop the conjecture-ancestry tier: flat weight order |
| `fof-deep` | `--fof-sat=1000000` | wall-bounded pre-pass (the default 20k-step cap, not the wall, starves SInE'd cones) |
| `fof-nopre` | `--fof-sat=0` | no pre-pass: the Horn/or equational lanes get the whole wall |
| `fof-or2` | `--fof-or=2` | eq-reified or-lane encoding (predicate atoms as `eq(p,true)`) |
| `fof-full` | `--fof-sine=0` | pre-pass on the FULL clausified set where the default SInE-cones it |
| `fof-split` | `--fof-split=2` | k-bounded ground case splitting on near-Horn sets (one Horn branch per choice); exits fast on any other shape |
| `fof-avatar` / `fof-avatar2` | `--fol-avatar=1` / `--fol-avatar=2` | AVATAR variable-disjoint component splitting in the pre-pass ([avatar.md](avatar.md)) |
| `fof-freq` | `--fol-sp=2 --fol-nwc=2.5` | reverse-frequency symbol precedence + multiplicative non-goal weight (Vampire `sp`, `nwc`) |
| `fof-sos` | `--fol-sos=1 --fol-sp=2` | set of support |
| `fof-wall` | `--fof-sat-wall=95 --fol-lrs=1` | the whole slice wall for the pre-pass, with the limited-resource strategy |
| `fof-selL` | `--fol-select=3 --fol-sp=2 --fof-sat-wall=95` | largest-negative literal selection |
| `fof-spb` | `--fol-spb=1 --fol-nwc=5` | conjecture-cone symbols above all others (Vampire `spb=goal`) |

Three mechanisms ride along:

- **Pre-pass SInE** (`--fof-sine`, default ON above 512 clausified clauses):
  `fof_sine_cone` replays `tp_sine_pass`'s trigger discipline (generality
  threshold `gt=1`, rare-cap `rc=64`, tolerance ladder 1.5/1.2/1.0 at full
  trigger depth) at the `FolClause` level, so the bounded saturation works the
  goal-relevant cone instead of an 11k-clause knowledge base. Only the
  pre-pass input shrinks - the equational lanes still see every clause, and a
  subset refutation is still a refutation. When no tolerance fits the
  threshold the LOOSEST cone stands (there is no capacity cap to fit, and
  over-tightening provably loses refutations). A cone that SATURATES without
  refuting is a proven miss for that subset, so the pre-pass retries once on
  the full clause set under the remaining wall guard; a saturation of the
  full set answers Satisfiable / CounterSatisfiable
  ([saturation.md](saturation.md)).
- **Oversized-clause drop** (`fof_ser_emit`/`tp_fof_push` soft mode): an
  axiom-side clause whose ifeq-encoded serialization blows the 2048-char
  `.pr` side bound is DROPPED instead of killing the run - the Mizar SET007
  families (ALG215+2, CAT034+2) carry a handful of giant definition clauses
  and every slice died on the first one. Dropping only shrinks the set,
  and refuses the Satisfiable claim; the goal-side pushes keep the hard
  give-up.
- **Pre-pass dedup**: every UEQ-tuned slice carries `--fof-sat=0`. Their
  pre-pass runs duplicated the `wm` slice's byte-for-byte (same clausified
  input, same selection) and burned up to 60% of the slice wall before the
  engine ever differed; on FOF input the pre-pass now runs only in the lanes
  that vary it (`wm` keeps the default discipline).

### 3.2 Satisfiable answers: finite models and saturations (FNT, SAT)

FindProof answers Satisfiable / CounterSatisfiable from three sources:

- a **one-element model**, found by the gate `fof_one_elt_sat`
  (`tools/atp_cli/fof_split.c`) and claimed by `fof_one_elt_claim`
  (the rest of this section);
- a model of size 1, 2, 3, ... from the **finite model builder**
  (`tools/atp_cli/fmb.c` over the CDCL solver of `src/cdcl/`;
  [finite_models.md](finite_models.md) has the encoding, the budget and the
  soundness argument). It runs as the `fmb` lane, the builder alone right
  after the gate: in a concurrent schedule `run_schedule` launches it first,
  in a slot of a tenth of the wall (1 to 15 s) that then goes to the next
  lane, and the one-core lists run it second (section 3.3). Its claim keeps
  every refusal listed below, refuses typed, arithmetic and higher-order
  input, and evaluates each record over the whole domain from the found
  tables. `THVM_ATP_FMB=0` switches it off;
- a **saturation that certifies a model**: of the clausal pre-pass, or of
  the equational engine on the ifeq encoding of a Horn set or on a UEQ
  problem ([saturation.md](saturation.md)).

Both models are checked against every original record before a claim; a
saturation claims on the completeness argument of saturation.md.

The one-element gate:

- **The gate.** It runs right after clausification, on the FULL clause set
  (every record's clauses; SInE, the pre-pass and the equational encoding
  all come later). In a one-element domain every term denotes the single
  element, so `s = t` is true, `p(t..)` reads one truth bit per predicate,
  and a quantifier is its body: the clause set's truth is a propositional
  formula over the predicate bits (`$true`/`$false` at their fixed value),
  decided by DPLL with unit propagation over literal-occurrence lists
  (tables sized by the input, so the 100k-clause knowledge bases are
  decided too; budget 1M decisions and 400M literal visits, past which
  the gate reports no model). It was added as a soundness gate for the
  eq/true/false encoding (a collapse-satisfiable set lets the or-tables
  refute spuriously); a refused claim still gives up after pass B.
- **Why the clausal model is a model of the problem.** NNF and naive
  distribution are equivalences. Skolemization, Tseitin (`aux <-> G`,
  both directions emitted) and the chunking of a clause wider than
  `FOL_WIDE_LITS` (64, pieces linked by named atoms, variable-disjoint
  components named first; resolving on the names gives the clause back)
  preserve models in the needed direction: a model of the result,
  restricted to the input signature, is a model of the input - and in
  one element every Skolem function maps to that element.
- **Why the claim does not rest on that argument.** Naive distribution
  used to emit clauses wider than `FOL_MAX_LITS` (then 64), which
  `fol_clause_new` refuses and the extractor SKIPPED while the record's
  other clauses survived: a silently weaker set. The first library sweep
  found the gate "satisfiable" on the Theorems LCL662+1.010 and
  LCL668+1.015 (and the CounterSatisfiable LCL669+1.020) that way. The
  extractor now chunks such a clause with named remainders
  (`fol_append_wide`), on the distribution and the Tseitin route alike;
  an allocation failure is the remaining drop path. The claim therefore
  re-evaluates every ORIGINAL record - as parsed, universally closed,
  the conjecture negated - under the assignment (predicates the search
  left open read false), and one false record withdraws it: that check
  is what withdrew the three LCL claims before the width fix.
- **Inputs whose parse can differ from TPTP semantics withdraw the
  claim:** numbers and distinct objects (interpreted as distinct values;
  the unquoting pass renames `"text"` and non-identifier numbers such as
  `-1`, `2.5`, `1/3` to fresh constants `dob<n>` / `num<n>`, and the
  claim reads their original spelling back from the rename table),
  `$`-symbols, a name at two arities or as both predicate and function, a
  stand-in spelled as a quoted lower word (`'w'` IS `w`, so the unquoting
  pass strips those quotes; the check stays as a guard), typed records,
  unexpanded nested `include()`, a comment left in the text
  (preprocessing blanks `%` and `/* */` comments; the check stays as a
  guard), records a premise selection left out (`tp_sine_text`, the typed
  relevance filter), roles outside axiom / hypothesis / definition / assumption /
  lemma / theorem / corollary / conjecture / negated_conjecture / plain.
- **Output.** `% SZS status Satisfiable` (no conjecture) or
  `CounterSatisfiable`, then `% SZS output start FiniteModel` in Vampire
  5.0.1's form (the builder's has `n` elements and a `distinct_domain`
  axiom): `tff` declarations, a `finite_domain` axiom over
  `'fmb_$i_1'`, one definition per symbol (constants `c = 'fmb_$i_1'`,
  function tables, propositions `p` / `~p`, predicate tables), every input
  symbol in the problem's own spelling (the stand-in names of the unquoting
  and long-name passes mapped back). Exit 0 makes it the schedule winner;
  it fires in the first slice to finish loading.
- **Verification** (outside the prover): `tools/casc/model_check.py`
  (own TPTP parser and evaluator; also checks the status claim and symbol
  coverage) and Vampire 5.0.1 `--mode model_check` (the block wrapped in
  `vampire(model_check,model_start)` / `model_end`, then the problem).
  `--one-elt-probe` (`THVM_ATP_ONE_ELT_PROBE`) stops after the gate: the
  library-wide soundness sweep's mode.

### 3.3 One core: the time-sliced sequence

With `--cores=1` or `THVM_ATP_SCHED_MAX_PAR=1`, `FindProof --schedule`
runs the same [C portfolio](README.md) as `TFindProof` for untyped
clauses (CNF), first-order formulas (FOF) and higher-order formulas
(THF). All attempts share the same deadline, including input
classification. The scheduled CLI can use the [higher-order witness
and finite-model searches](higher_order.md#higher-order-witnesses).

The scheduler looks for input markers outside line comments. It expands
includes to identify unit equality. In that case it passes the expanded
text to the portfolio with each record's origin and a flag indicating
whether premise selection removed records. Each solve gets a private copy.
For the other inputs it passes the original text so the higher-order
model checker can see every declaration and axiom before any selection
or translation. Both paths retain the original file name for includes
and proof citations.

With `--proof`, the CLI emits a single SZS block per certificate. When
unit-equality saturation establishes satisfiability without a model, the
CLI can try to construct one on the original input. It spends at most
4% of the wall, capped at 3 s and the time left. The saturation result
stands if the extra search finds no finite model.

An explicit `--lane` runs in isolation. History export and per-slice
diagnostics (`THVM_ATP_HISTORY_EXPORT` and `THVM_ATP_SCHED_ERRDIR`)
need separate processes. The scheduler also uses the process lists when
`THVM_ATP_FOF=0` or `THVM_ATP_FMB=0` disables a search.
`tests/atp/atp_sched_general.sh` exercises both paths and checks the
certificates from the one-core portfolio.

- **The process lists.** `tools/atp_cli/main.c` selects `SEQ_TFF` for typed first-order input
  over uninterpreted sorts, and `SEQ_TFA` for typed input with arithmetic.
  Unit equality uses `SEQ_UEQ`. Other inputs use `SEQ_REST`. The hand-picked `SEQ_TFA` runs `wm`
  first, whose front end runs the arithmetic decision (at a 15 s wall it
  proves 89 of the 131 TFA gap and guard problems the one-core run
  proves), then the in-process portfolio's three encodings of the
  arithmetic with its lists (`sup-vamp`, `sup-tfa-native`, then `sup-tfa`,
  `sup-tfa-nat` and `sup-tfa-ax2`, the lanes of
  [typed_first_order.md](typed_first_order.md)'s table), then the
  `SEQ_REST` lanes that proved TFA problems there (`sup-lpo-sos`,
  `tgt-fold`, `sup-noax`, `sup-sine-urr`, `fof-avatar`). The three TFA
  lanes sit at the end of `SCHEDULE[]`, so the concurrent order of other
  inputs does not change.
  Each list gives the lanes in launch order with limits in seconds at a
  120 s wall. The limits scale with `--wall` (rounded up, at least 1 s).
  Each lane starts from scratch, so a lane may appear twice with a longer
  second limit. The TFF list skips a retry when rounding gives it the
  same limit as the first attempt. Whatever wall the list
  leaves goes to the lanes of `SCHEDULE[]` in order, each with all of it, so
  `wm` gets it first and a lane that exits early hands it on. A lane that
  proves ends the run, so its proof emission may go on to the schedule's
  wall (the slice reads it from `FINDPROOF_EMIT_WALL`), not stop at the
  lane's limit: cut at a 1 or 2 s limit, the emission withheld proofs it
  could not finish and the run printed a bare status. A lane whose front end
  decided the problem (the Horn release reached the goal) rebuilds its proof
  in the engine on the same wall, for the same reason. The two `thf-comp`
  slices of `SEQ_REST` are THF only and set by hand from a TH0 sample (the
  training sample has no THF), so a refit must carry them over; on any other
  input the lane exits at once and hands its slice on.
- **Goal predicates.** The one-core TFF list includes a short `sup-pred`
  attempt. It keeps all conjecture clauses and the premise clauses with
  a non-equality predicate head shared with the conjecture. Predicates
  introduced during clausification are excluded from the match. The
  in-process solver assigns this attempt up to one second of its first
  clausal lane for TFF over uninterpreted sorts. The existing lanes still
  have access to the full input, and saturation of the selected subset
  cannot establish satisfiability of the problem.
- **The fit.** Every lane alone (`FindProof --lane=NAME --wall=20`, one core
  per run) ran on a stratified TPTP training sample disjoint from the
  baseline sample. `tools/casc/fit_schedule.py` reads those runs and
  repeatedly takes the (lane, limit) that solves the most problems no earlier
  slice solved, per second of limit plus 0.3 s of launch overhead. Once every
  problem some lane solves is covered, it goes on until each is solved by two
  distinct lanes, a hedge for problems the sample lacks: covering each
  problem once leaves the rest of the wall to one lane, and on the baseline
  sample that version lost five problems that lanes outside the list
  (`fof-best`, `unfold`, `wm` on UEQ) prove in seconds. The training sample
  has 353 problems (60 UEQ; 60 CNF, 59 FOF, 57 FNT, 58 SAT and 59 TF0 for the
  rest). The UEQ list covers the 50 that some lane solves within 20 s in 83 s
  of limits, where the best single lane (`twee-raw`) solves 41; the other
  list covers 118 in 75 s, where `wm` solves 99. Most limits are 1 or 2 s.
  The TFF list uses 142 realistic TypeTheory training problems, of which
  73 were solved by at least one lane in the per-lane harvest. It starts
  with clausal lanes to favor proofs without equality encoding and gives
  `otter-lpo` an early slice for distributivity identities such as
  `squareIdentity`. At 20 s on 142 held-out realistic TFF problems, the
  TFF and general lists each prove 53, with 14 and 12 proofs respectively
  checked as `VerifiedGood`. Both lists prove 7 of the 30 competition TF0
  sample problems.
- **The finite model builder** runs second in the process sequences. It gets
  16 s in `SEQ_UEQ` and 6 s in `SEQ_REST` at a 120 s wall (6 s and 2 s at
  30 s), since most models it finds take well under a second (section 3.2).
  With it the sequence answers 18 of the 30 FNT and 24 of the 30 SAT problems of the
  baseline sample at 120 s ([finite_models.md](finite_models.md)).
- **Many cores keep the race.** With more than one slot every proof lane
  launches with the whole remaining wall and the first proof wins, as above;
  only the `fmb` lane goes first, in a slot of a tenth of the wall that then
  passes to the next lane (section 3.2).

#### First-order premise selection

The default one-core in-process schedule tries several small searches
on untyped first-order formulas with at least 12 clauses, outside the
effectively propositional fragment. Explicit ordering, forward subsumption
resolution or set-of-support options disable these extra passes. The
portfolio chooses the searches by clause count. Each can also run alone
with `THVM_TPTP_LANE`.

| Lane | Search |
|---|---|
| `focus-near`, `focus-wide` | Select formulas within two rounds of the goal or use a more permissive threshold for one round. Split independent components. |
| `focus-neg`, `focus-urr` | Start with a narrow selection and prefer negative literals. The second search also tries unit-resulting resolution. |
| `focus-age`, `focus-inc` | Favor light clauses with a small age queue. The second search also uses propositional simplification. |
| `focus-queue`, `focus-order` | Balance age and weight equally and select premises during preprocessing or at the formula level. `focus-queue` also applies [extensionality resolution](vampire_trace.md#extensionality-resolution). |
| `focus-sos` | Start with the axioms active and expand the set of support under lexicographic path ordering. |
| `focus-support`, `focus-active` | Select premises up to four rounds away from the goal, put the selected axioms in the active set and combine unit-resulting resolution with simplifying rewrites. The second search selects premises during preprocessing. |
| `focus-ground` | Name compound ground terms in the goal and combine splitting with partial redundancy checks. |
| `focus-lrs` | Limit clause weights using an estimate of the selections that fit in the remaining time. |
| `focus-arity`, `focus-prune` | Order symbols by arity. The second search first filters premises by relevance. |

The [opening probes](finite_models.md#where-it-runs) reuse the loaded
clauses. Above 2,000 clauses they come after the slots of
`TPTP_LARGE_SLOTS`: the model search takes up to 0.9 s of 15 there, and most
proofs need less than 0.1 s. Below 512 clauses the slots of
`TPTP_SMALL_SLOTS` follow, from 512 up those of `TPTP_LARGE_SLOTS` (next
section). A failed selection leaves the full problem available. Saturating a
subset cannot establish satisfiability.

`tests/atp/atp_inproc_fof_focus.sh` checks each lane on an included
axiom set, replays its proof and changes the conjecture to an open goal.

#### First-order inputs: fitted slots

First-order inputs of 12 clauses or more outside the effectively
propositional fragment open with lanes and slots from a table in
`tools/atp_cli/tptp_portfolio.c`, in seconds of a 15 s wall:
`TPTP_SMALL_SLOTS` below 512 clauses and `TPTP_LARGE_SLOTS` above. They run
for the first fifth of the wall. [Vampire's schedule](#vampires-schedule)
has the rest.

Two slots open every first-order input of up to 2,000 clauses outside the
effectively propositional fragment, right after the first probe of the model
search (`TPTP_OPEN_SLOTS`). `vs-ott+10_1c` (0.05 s) saturates without
splitting: of 418 satisfiable problems the probe leaves open it settles 49,
in 3 ms at the median. Clausal input takes this slot too. When a proof is
asked for, the model search then gets up to a quarter of the wall to replace
the saturation by a finite model, which can be checked.
`vamp-x-tgt-net` (0.25 s) runs under a
[learned clause priority](clause_net.md) and has a longer slot later. In the
table for large inputs five more lanes under the same priority follow, 0.6 s
each. Those five were not part of the fit below.

The tables were fitted. 87 lanes of the portfolio and 74 of Vampire's casc
strategies (`TPTP_VS_LANES`, the `vs-` lanes, which make their own
clauses as Vampire does) each ran alone for 1.5 s on 354 problems that the
portfolio missed or proved late. `tools/casc/fit_slots.c` then picks the
(lane, slot) pair with the most new problems per second until the time is
spent, and puts the pairs in the order of their gain per second. In
ten-fold cross-validation, with the versions of one problem in one fold,
the fit proves 318 of the 354 where the earlier schedule proves 280.

Both tables were fitted again with the lane under the net and nine more
strategies among the candidates, on 503 small and 299 large inputs that
neither the net's training nor any test set holds. Then the tables were changed
by hand, after their first version lost 11 and gained 4 of 1,185 further
theorems: a slot of 3 s for `vamp-x-tgt-net` in the small table, one of 0.5 s
for `vs-lrs+10_1` in the large one, and fewer short slots at the end of both.
Against the net lane for 3 s in front of the earlier tables, one core at 15 s:

| Problems | Before | After | Both solve, mean time |
| --- | --- | --- | --- |
| 1,185 theorems, held out | 841 | 844 (9 gained, 6 lost) | 0.49 to 0.39 s |
| the 1,185 theorems behind the change by hand | 867 | 870 (5 gained, 2 lost) | 0.48 to 0.40 s |
| 1,084 satisfiable or open problems, which chose the first slot | 756 | 763 | 0.44 to 0.19 s |
| 251 large inputs, 240 of them in the fit | 111 | 121 (12 gained, 2 lost) | 2.96 to 1.44 s |

On held-out theorems the count is a draw; what the tables buy is time. These
runs gave the tables the whole wall. Their ends have since made room for
Vampire's schedule, which the numbers do not include.

A slot counts the lane's search. The clauses a lane makes for itself take
from 0.02 to 0.5 s on such inputs, as long as many slots, so each lane also
has up to 0.01 of the wall for them. On 304 inputs of more than 2,000
clauses this and the order above prove 101 problems instead of 99, 52
instead of 31 of them under a second. `SETUP=0.15` makes `fit_slots` count
the same way.

A lane that infers only with the clauses of the goal (`sos=2` and `sos=3`)
is left out where the input has no goal.

#### Vampire's schedule

After the fitted slots the portfolio runs the strategies of Vampire 5.1.2 in
the order and with the time of its one-core CASC mode, each as the lane that
[follows it](vampire_trace.md). `tools/atp_cli/tptp_schedule.c` holds one
table for each kind of problem, written by
`tools/casc/vstrat.py slots SCHEDULE`:

| Table | Problems | Lanes | Starts at (share of the wall) |
| --- | --- | --- | --- |
| `TPTP_FOF_SCHEDULE` | first-order, and typed without arithmetic after the model searches | 268 | 0.2 |
| `TPTP_CNF_SCHEDULE` | clausal | 164 | 0.2 |
| `TPTP_EPR_SCHEDULE` | [effectively propositional](epr.md) | 36 | 0.3 |
| `TPTP_TFA_SCHEDULE` | typed with arithmetic | 133 | 0.2 |

A slot is the time of Vampire's at 5,500 million instructions a second and a
wall of 15 s, and scales with the wall. The first lanes of the first-order,
clausal and effectively propositional tables, two to five, are our own. Runs of Vampire's model finder are left out, since the
portfolio has its own [model search](finite_models.md). It keeps 0.12 of the
wall after the first-order table and 0.08 after the effectively propositional
one when it can go on from where it stopped. The strategies' choice of split
models by Z3 (`sas=z3`) is not reproduced.

A lane that asks for another reading of the input (its clausifier, naming
threshold, arithmetic axioms or input passes) loads the problem again, unless
it makes [its own clauses](vampire_trace.md#the-lanes-own-clauses). A slot
does not pay for that load, and the next slot takes the input as it stands. A
load that would not end in the slot's time is skipped with its lane, judged by
the time of the last one.

Among the typed strategies the theory axioms change most often. Where a load
takes more than 0.02 s, one with every theory axiom serves all the lanes that
follow Vampire, and a lane under `tha=1` (`theory_axioms=off`) or `tha=2`
(`some`) leaves its axioms out itself (`fof_lane_theory_open`). Its symbols
are then numbered with those of the axioms present, which Vampire does not do.
`HWV090_2`, with 40,000 formulas, spent 6 of 15 s on loads before.

Typed problems without arithmetic first get 0.2 s for
[models on number lines](finite_models.md#infinite-models-on-number-lines)
(`linear-model`), which no finite domain and no saturation would end.

The decision to use the schedule, its starting points and the lanes in front
of it were chosen on the CASC sample that the comparison with Vampire uses, so
counts on that sample are not held out. On the typed arithmetic theorems of
the TPTP outside that sample the default solved 943 of 1,084 at 3 s; the 114
lanes run alone solved 18 of the 150 problems it had left open in an earlier
run, so other slots would win little there.

The two completion lanes of the clausal table (`ueq-tgt-fold`, `ueq-wm`)
read the clauses as equations and run on Horn clauses only. Of 2,357 clausal
proofs in two samples 66 came from completion, every one of Horn clauses, and
on the others these lanes took up to 1.5 s of the 12.

The order and lengths of the clausal table were fitted anew, and rejected.
Every slot and the lanes under the net ran alone on 380 clausal training
problems, 200 of which the default does not prove within 3 s. One table was
fitted on each half of the problem families and judged on the other half. By
the times of the slots alone the fitted tables would prove 100 of the 200 and
the present one 87. In real runs of 15 s they proved 108 and the present one
112 (14 gained, 18 lost). The first model gave every slot its full length;
a slot that runs dry ends early, though, and the later ones start sooner. A
replay with each problem on its own clock matches the default's proofs (107
of 234 against 114, 105 of them the same), and on it a fitted order proves
107 to 114 held out and the present one 114. So the order stays.

#### Clausal search

For untyped problems in conjunctive normal form (CNF), the default
in-process portfolio chooses searches by clause count, the presence
of equality and other predicates, the number of non-unit clauses and
whether a clause has two positive literals. This applies from two
seconds upward, with the default ordering and naming threshold.
Unit equality problems retain their own schedule. Explicit strategy,
ordering, subsumption resolution or set-of-support requests bypass
this selection.

The following searches use the loaded clauses. Each has a fresh
passive queue. Set `THVM_TPTP_LANE` to a name in the table to run
that search alone.

| Lane | Search |
|---|---|
| `cnf-reverse` | Reverse the polarity preference of selection 1003 and use backward subsumption resolution. |
| `cnf-target` | Name compound goal terms, including terms with variables, and split independent components. |
| `cnf-queue` | Separate clauses by distance from the goal and use lexicographic path ordering. |
| `cnf-support`, `cnf-unit` | Start with active axioms and use unit-resulting resolution. Only the former uses AVATAR splitting. |
| `cnf-positive` | Combine reverse polarity with separate queues by positive literal count. |
| `cnf-age` | Choose one clause by age for every 128 by weight. |
| `cnf-ground` | Name ground goal terms and check partial redundancy. |
| `cnf-goal` | Prefer clauses close to the goal and simplify by propositional unit propagation. |
| `cnf-ext` | Combine [extensionality resolution](vampire_trace.md#extensionality-resolution) with partial redundancy and splitting. |

On most inputs, [opening probes](finite_models.md#where-it-runs)
can refute the clauses before the first model search resumes. A set of at
most 2,000 clauses with equality and no more than two non-unit clauses first
gets two short saturations with complete strategies (`vamp-x-s10` and
`vamp-lpo-av`), because a set that saturates has a model and the later
lanes are mostly incomplete. All slices share the original deadline.

The next lanes and their slots come from three tables in
`tools/atp_cli/tptp_portfolio.c`: `TPTP_CNF_SMALL_SLOTS` up to 64
clauses, `TPTP_CNF_SLOTS` up to 512 and `TPTP_CNF_LARGE_SLOTS` above. They run
for the first fifth of the wall, before
[Vampire's schedule](#vampires-schedule).
They were fitted as the [first-order slots](#first-order-inputs-fitted-slots)
were: 90 of Vampire's casc strategies and 87 lanes of the portfolio each
ran alone on 406 problems that the portfolio missed or proved late, none
of them in the comparison sample.

[Effectively propositional problems](epr.md) skip these additional
queues except for a short `cnf-age` attempt before grounding when
there are at least 4,000 clauses. `tests/atp/atp_inproc_cnf_focus.sh`
checks all ten lanes on an included axiom set, replays the proofs
and changes one constant to give a satisfiable problem.

## 4. The saturation engine (what a slice actually does)

Each slice runs the shared completion engine (`src/atp/`: the `_.c` spine
includes one file per subsystem into a single translation unit; flatterm cells
`AtpFtCell`, not heap terms). The core
loop is unfailing KB completion:

1. **Orient** each equation into a rule under the reduction ordering (KBO by
   default, LPO available via `--ord=lpo`). Unorientable equations become
   two-way constrained rules.
2. **Select** a critical pair from the passive queue. Selection is the heart of
   the strategy: the WM preset uses Waldmeister's MixWeight + formation-age
   interleave; the `twee` slice uses Twee's CP score (`--cp-weight=8`), pure
   best-first (`--w2-modulo=0`), and Twee's passive re-scoring discipline
   (`--cp-set-ir-budget`).
3. **Normalize** the selected pair against the current rule set (the flatterm
   normalizer, discrimination-tree indexed).
4. **Redundancy**: drop the pair if it is joinable / subsumed. Levers here:
   ground-joinability (`--lazy-ground-join`), backward subsumption/demodulation,
   the Twee `simplerThan`-gated join (`--simpler-join`), encompassment
   demodulation (`--encompass-demod`).
5. **Add** surviving pairs as new rules, interreduce, and check whether the
   goal's two sides now have a common normal form. If so: PROVED.

Key faithfulness details that took the most work:

- **Lazy rule store**: rule slots hold TAG_NUM sentinels at birth, mirroring
  authoritative flatterm sides; materialize-at-birth policy keeps the default
  trajectory byte-identical to Waldmeister.
- **Single-walk CP formation**: native critical-pair formation matching WM's
  trajectory (default on).
- **N-way rank cache**: the CP selection comparator is memoized byte-identically.
- The default `wm` path is **byte-faithful to real Waldmeister** - verified by
  insert-trace stream comparison against reference runs (143/148 notable-corpus
  rows byte-perfect; the residue is WM-side timeouts). All extensions are
  opt-in flags or separate slices, never changes to that path.

## 5. Borrowed mechanisms (the extensions over Waldmeister)

- **Twee's join discipline** (`--simpler-join`, `--cp-set-interreduce`,
  `--orphan-murder=0`): the `simplerThan`-gated join culls CPs plain
  joinability keeps; passive re-scoring on Twee's task discipline (freq 10s +
  5% budget, `--cp-set-ir-budget=5`) instead of an every-16-rules full sweep
  (3x the throughput); removing Waldmeister's Waisenmord (orphan murder) so
  parent-collapsed CPs survive to be re-scored the way Twee does. These flip
  the lattice/group residuals (LAT149, GRP177/706/753/766). The task
  discipline runs on process CPU time, Twee's own clock (`Task.hs` reads
  `getCPUTime`), so a slice descheduled by a loaded machine sweeps at the
  same selection indices as an unloaded one.
- **AC-completion** (`--full-ac`, not in the schedule): the engine has a full
  AC subsystem (AC-matching, Stickel AC-unification, AC-flatten/canon in
  `src/atp/ac.c`). `--full-ac` auto-detects AC operators (from their
  commutativity+associativity axioms) and runs AC-modulo completion; `=2`
  gives up instantly when no AC operator is detected. Its former wins on the
  ring family (RNG021-6 and neighbours) came from an AC-matching soundness bug:
  with both AC-match bugs fixed, the sound matcher no longer finds those short
  proofs (RNG021-6 now times out) and a sound `full-ac` lane recovers none of
  them, so the slice stays commented out of `SCHEDULE[]`. The CASC-J13 false
  refutations (LAT016-1, RNG030-6/031-6/032-6) stay non-refuting under the
  sound matcher (`tests/atp/soundness` covers them).
- **Vampire's definition unfolding + goal naming** (`--def-unfold`, `--tgt`,
  and their composition - the `unfold`/`unfold-tgt`/`tgt` slices above).
- **Existential-goal lanes**: the Twee equals encoding (`--equals-goal`) and
  the goal-descendant narrowing queue (`--narrow-queue`).
- **Vampire's LPO ordering** (`--ord=lpo`): LPO orients permutative laws KBO
  cannot. It runs in the `otter-lpo`, `otter-lpo-cmin` and `otter-ladr`
  slices, each paired with a `--sym-prec` symbol precedence
  (`const-frequency`, `const-min`, `ladr`) and the Otter simplification set
  (`--otter`); see [vampire_port.md](vampire_port.md).
- **Encoded-Horn condensed detachment** uses forward and backward chaining,
  weight limits and generalization subsumption. An independent route for
  Horn clauses is Waldmeister completion over the `ifeq` encoding.
  `THVM_TPTP_LANE=horn-wm bin/tptp_inproc --wall=15 --proof FILE` runs the
  existing completion stage with the full wall, canonical input and no
  clausal search or Horn release. This route can derive intermediate clauses
  beyond the variable bound of the condensed-detachment pass. A proof cites
  the original clauses via `equality_encoding` and uses critical pairs.
  The lane accepts untyped clausal input and requires the loaded clauses to
  be Horn. For pure unit equations use `--ueq-lane=wm`. The lane retains the
  embedded queue, memory, wall and source checks. It makes no model claim.
- **Ground-CC endgame** (`--goal-narrow`, opt-in): ground congruence closure
  over R's ground slice + goal-cone e-matching (`src/atp/goal_narrow.c`),
  budgeted by the `--gn-*` caps.

## 6. The proof story

Competition output is quiet by default: in `--schedule` mode stdout carries
exactly one SZS status line (plus the proof block), and the engine's progress
chatter is suppressed; `--verbose` (or `THVM_ATP_VERBOSE=1`) restores
everything for development.

A winning slice can emit a full proof (`--proof`): `cli_proof_hook` sources the
goal from GC-rooted engine state, `cli_resolve_step_trace` replay-verifies each
citation in the trace domain, and treatment-compressed records are expanded
into single-rewrite steps at emission so every emitted step is one verifiable
rewrite. Provenance is explicit end-to-end:

- **UEQ**: `cnf(..., inference(orient|step|cp, ...))` chains from file-cited
  axioms to `$false` in an `SZS output start CNFRefutation` block.
  For folded goal clauses, the proof writer reverses each named term's
  unfolding steps. This preserves the cited definition when two
  definitions can fold the same subterm.
- **Horn releases**: released units carry `inference(hyper_resolution, ...)`
  records citing their premise cone.
- **FOF**: the conversion chain is emitted per record -
  `nnf_transformation -> skolemisation -> cnf_transformation`, then
  `equality_resolution_with_deletion` where that changed the clause and
  `equality_proxy_replacement` in an equality proxy lane - followed by
  `resolution` / `superposition` / `equality_resolution` steps from the
  clausal pre-pass, closing at `$false` (verified on SEU140+2, 1.4 s,
  2026-07-16).
- **AVATAR**: a refutation through the guard theory prints Vampire's
  `avatar_definition`, `avatar_component_clause`, `avatar_split_clause` and
  `avatar_contradiction_clause` records and closes with an
  `avatar_sat_refutation` that cites an unsatisfiable core of the split and
  refutation clauses; CheckProof decides that step with the CDCL solver
  ([avatar.md](avatar.md)).

Every record must follow from its CITED premises alone - the ProoVer rules
and CASC's derivation verifier (GDV) judge each step that way, and strict
`bin/CheckProof` is the oracle.  The emitter therefore spells out every rule a
record applies (2026-09-29):

- **Clausal pre-pass**: forward demodulation normalizes each derived clause
  before it is stored; the inference record now carries the raw conclusion
  (`p<id>_f0`) and each rewrite is its own `demodulation` record citing its
  unit equation (CSR021+1's resolution record had applied an uncited
  `plus(n2,n1) -> n3`).
- **Fresh-symbol definitions** (goal flattening, tgt, the distributivity
  names) are `introduced(definition, [new_symbols(definition, [sF<k>])])`,
  one symbol each.  Under `--tgt-fold` a definition over another fresh
  symbol, the folded goal, and folded conjecture units are printed in their
  RAW form (every fresh application expanded - a problem formula or a
  definition over problem symbols) followed by single-rewrite fold steps,
  each citing the definition it folds by.  Definition identity comes from the
  engine feed (`PrProblem.sym_def_trace`), never from shape: a folded unit can
  read `sF89(X1,X2) = b`.  The clausal lanes' goal transformation
  (`--fol-tgt`, `FofPpCfg.tgt`) prints each constant's definition over the
  earlier ones (`sdtasdt0(sk0,xa) = sk1`); CheckProof reads that use of
  `sk0` in another definition as a use, not a second introduction
  (`pc_check_definition`), where it left the NUM422+1 proof Unknown.
- **The problem's own signature**: quoted atoms (`qtd<N>`), hashed long names
  (the 64-char cap) and curried wide functors (`ap2` chains) are internal
  encodings; `cli_proof_write` maps every emitted record back, so leaves are
  formulas the problem actually states.

CheckProof recomputes a claimed `nnf_transformation` within a task budget
and compares the result by binder scope. The two copies of a quantified
formula in an expanded equivalence can use independent variable names.
The usual entailment check handles steps that differ from this normal
form.

CheckProof also replays FindProof's own clausification. A `skolemisation`
step is compared with both Skolemizations of its parent, over the
universals the existential's scope uses (`fol_skolemize_min`, the
clausifier's) and over every enclosing universal, with the conclusion's
universal prefix in any order (`pc_skolem_step_matches`). A
`cnf_transformation` step that uses the clausifier's names `def<n>` is
checked with every other named clause of the same parent: the parent's
definitional CNF is replayed (`fol_pg_extract_clauses` at the naming
threshold, or `fol_tseitin_extract_clauses`), and one shift of the name
numbers must make each of those clauses a clause of the replay
(`pc_defcnf_group_matches`). Each name must be fresh, and maps only to the
group's own names.

What strict CheckProof still cannot confirm is esa conversion (the FOF
equality encoding and its `ifeq`/`true`/`false` helper axioms, other
provers' definitional CNF), large NNF/prenex equivalences beyond its
bounded saturation, and terms wider than its arity cap (TOP052-1's
tuple/140): those proofs stay `Unknown`, never `VerifiedBad`.

Verification is two-layer, both verified 2026-07-16 on a fresh LAT171-1
portfolio proof (0.3 s to prove):

- `tools/casc/proof_dag_check.py proof.p` - a fast closed-DAG validator:
  every cited parent exists, no cycles, the derivation closes at `$false`
  ("135 records, 15 leaves, CLOSED").
- `FindProof --check --szs proof.p` - the independent checker
  (`tools/proof_check.c`, the ProoVer CheckProof entry): replays equational
  routes, superposition replay for critical-pair records,
  unfailing-completion sessions for the residue, per-step OOM containment
  (`% SZS status VerifiedGood` in 0.01 s on the sample).
  With `THVM_PROOFCHECK_DBG=1`, each checked step reports a verdict and
  an optional reason. Entailment checks distinguish a confirmed consequence,
  a countermodel and an undecided search. A countermodel using only a
  partial set of premises leaves the step undecided.

  For a unit rewrite with two parents, `pc_unit_demod` walks the source
  and conclusion together. It matches both faces of the rule at each
  changed site and checks all shared variables against one substitution
  for the whole source. This handles simultaneous replacement of repeated
  subterms without building a separate result for every position.
  The walk uses an explicit stack and preserves the sign of a disequation.
  A mismatch leaves the other replay methods available.

  One record can combine function definition elimination, inequality
  splitting and subterm naming. It carries the final rule name, either
  `inequality_splitting` or `definition_folding`. The unary predicate
  definition separates the two groups of equations in the citation list.
  `pc_split_inequality` expands the source disequation with the first group
  and the conclusion's argument with the second. One source side must equal
  the predicate's fixed ground term. The other must match the expanded
  argument under one substitution, including repeated variables.
  `tests/atp/atp_unit_rewrite_checker.sh` checks both ground and variable
  arguments and rejects changed or missing definitions and inconsistent
  bindings.

## 7. The open gap (2026-07-16 sweep)

19 CASC-30 problems remain unsolved at the 2026-07-14 240 s sweep:
COL002-5, the deep group cluster (GRP196-1, GRP661..664-12, GRP678-1,
GRP690/692/694/695-1), KLE122-10, LAT138-1, LAT186-10, the LCL '-10' towers
(LCL148/306/339/348-10), and NUM284-10.014. Two of these now prove standalone
via the `unfold`/`unfold-tgt` lanes that landed after that sweep (COL002-5
0.02 s, KLE122-10 6.7 s - both re-verified locally 2026-07-16), so the
next full sweep should reflect them.

The remaining binding constraints, measured:

- **Raw throughput + memory at 1M+ CP queues** (the GRP67x/69x cluster):
  aggressive slices hit the RSS guard or starve selection; the proof-trace
  and queue stores dominate memory.
- **Dual-ACI lattices** (LAT138-1): meet+join both AC+idempotent; our
  AC-completion explodes where ordered completion with
  ground-joinability-modulo-AC would breeze through.
- **Condensed-detachment generative towers** (the LCL residue): the CD lanes
  reshape the search but the deep '-10' family needs more.

The standing lesson from mining Vampire's source: its UEQ edge is **portfolio
breadth** - ~400 auto-sampled single-strategy configs (ordering x symbol
precedence x selection x demodulation), dominated by LPO and
symbol-precedence-by-frequency, with no AC reasoning. thvm's complementary
edges are the WM-faithful trajectory, the exit-fast transform lanes, and encoded-Horn CD - the union now outscores
Vampire on all three corpora at equal conditions (the standing table at the
top of this document).
