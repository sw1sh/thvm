---
Template: TechNote
Name: AtpMethods
Title: 6. Methods and Presets for TFindProof
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/AtpMethods
Keywords: [theorem proving, ATP, Method, preset, portfolio, Waldmeister, Vampire, Twee, EProver, SInE, AutoPrecedence, GoalDirected, ENIGMA]
RelatedGuides: [THVMLink]
RelatedTutorials: [ATP, CASCBenchmarks, Waldmeister, GnnGuidance, SMT, TPTPImport, Disproof]
---

The completion engine of [TFindProof]() has many settings: how the critical pairs (CPs) waiting in its queue are ranked, which ordering orients equations into rewrite rules, whether the search also works from both sides of the goal, which redundant critical pairs are deleted, and whether the axioms are filtered before the search. The [Method]() option gathers them. A setting takes one of these forms:

| | |
| --- | --- |
| <code>[Method]() -> {"Completion", *opt* -> *val*, …}</code> | a single configuration with explicit suboptions |
| <code>[Method]() -> "*name*"</code> | a named configuration modeled on another prover, such as `"Waldmeister"` |
| <code>[Method]() -> {"*name*", *opt* -> *val*, …}</code> | a named configuration with some suboptions changed |
| <code>[Method]() -> "*schedule*"</code> | a schedule of configurations tried in turn, such as `"Portfolio"` |
| <code>[Method]() -> [Automatic]()</code> | a schedule chosen from the structure of the axioms (default) |

These functions show what a setting does and support the learned configuration:

| | |
| --- | --- |
| <code>[TAtpSchedule]()[*method*]</code> | the configurations a setting tries in turn |
| <code>[TAtpDescribeMethod]()[*method*]</code> | the suboptions a setting resolves to |
| <code>[TRelevantAxioms]()[*conjecture*, *axioms*]</code> | the axioms kept and dropped by the relevance filter |
| <code>[TAtpCpDataset]()[*conjectures*, *axioms*]</code> | features of the critical pairs of proofs, labeled by their use in the proofs |
| <code>[TAtpTrainScorer]()[*dataset*]</code> | train a model that ranks critical pairs |
| <code>[TAtpSetLearnedScorer]()[*model*]</code> | make *model* the ranking of the `"ENIGMA"` configuration |

## Examples by problem

### A group theorem

The default setting, [Automatic](), detects that the axioms are those of an abelian group and tries configurations suited to them first:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms"]
```

The `"AppliedMethod"` spec shows the configuration that found the proof, here the first of the schedule, which ranks critical pairs by the `"Mix"` weight and chooses the precedence of the symbols automatically:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms", "AppliedMethod"]
```
<!-- => {"Completion", "CriticalPairWeight" -> "Mix", "Ordering" -> "KBO", "AutoPrecedence" -> True, "SelectionRatio" -> 51, "RHSInterreduce" -> True, "UnfailingCP" -> True, "CPSetInterreduce" -> True} -->

### A search from both sides of the goal

`"GoalDirected"` adds to completion a search that rewrites both sides of the goal towards each other, which can close a goal whose two sides have no common normal form under the rules derived so far. Double negation in a Boolean algebra:

```wl
TFindProof["DoubleNegation", "BooleanAxioms", Method -> "GoalDirected", TimeConstraint -> 5]
```

### A single-operator axiomatization

The axioms of `"WolframAxioms"` use a single operator, and the commutativity of that operator is an equation that cannot be oriented. A configuration that proves it searches from both sides of the goal, orients equations with the lexicographic path ordering (LPO), ranks the constants of the goal above every operator, ranks critical pairs by their size alone and forms critical pairs with both sides of equations that cannot be oriented:

```wl
TFindProof["Commutativity", "WolframAxioms", Method -> {"GoalDirected", "Ordering" -> "LPO", "SkolemHighest" -> True, "CriticalPairWeight" -> "Add", "UnfailingCP" -> True}, TimeConstraint -> 10]
```

For a single-operator axiomatization, [Automatic]() runs the `"Waldmeister"` configuration first, with six shares of the time, since it is the configuration that proves the deeper theorems, such as the associativity of the Or operation built from the operator of `"WolframAxioms"`:

```wl
First[TAtpSchedule[Automatic, "OrAssociativity", "WolframAxioms"]]
```
<!-- => {"Waldmeister", "ScheduleShare" -> 6} -->

### Filtering the axioms

The `"AxiomRelevance"` suboption filters the axioms before the search. `"SInE"` selects axioms by following symbols from the goal, as the Vampire prover does:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms", Method -> {"Completion", "AxiomRelevance" -> "SInE"}]
```

The `"RelevantAxioms"` spec shows the selection. Each of the four axioms of an abelian group shares a symbol with the goal, so all four are kept; the filter matters for theories with many axioms:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms", "RelevantAxioms", Method -> {"Completion", "AxiomRelevance" -> "SInE"}]
```
<!-- => <|"Kept" -> {Inactive[Equal][a_ ⊗ (b_ ⊗ c_), (a_ ⊗ b_) ⊗ c_], Inactive[Equal][a_ ⊗ b_, b_ ⊗ a_], Inactive[Equal][a_ ⊗ OverTilde[1], a_], Inactive[Equal][a_ ⊗ OverBar[a_], OverTilde[1]]}, "Dropped" -> {}, "Mode" -> "SInE"|> -->

### Premise selection for clausal search

`Method -> {"Clausal", "AxiomRelevance" -> "SInE"}` runs the clausal
SInE attempt in the Wolfram Kernel. For typed first-order input it
selects original formulas before type erasure. Use
`{"SInE", "SineTolerance" -> 3, "SineDepth" -> 2, "SineGenerality" -> 8}`
as the value of `"AxiomRelevance"` to tune the relative trigger tolerance,
propagation depth, and unconditional frequency threshold. A depth of 0
continues to closure. A tolerance of [Infinity]() permits every symbol
in a formula to trigger it. The FindProof equivalent is
`--fof-sup=1 --fof-sup-only=sup-sine` with
`--formula-sine-tolerance`, `--formula-sine-depth`, and
`--formula-sine-generality`. Use `-1` for unlimited tolerance on the command line.
Set `"FormulaSInEIncluded" -> True` (CLI `--formula-sine-included=1`) to keep
all top-level formulas in the main problem file as SInE seeds and prune only
formulas pulled in through `include(...)` directives (Vampire's `ss=included`).

`Method -> {"Clausal", "AxiomRelevance" -> "MePo"}` runs the clausal
superposition attempt with weighted premise selection in the Wolfram
Kernel. The selector ranks input formulas by their symbols in common
with the goal, gives rare matches more weight, then uses the symbols
from selected formulas to guide the next round.

Both clausal attempts derive equality resolvents from compound
disequalities in the selected input before the main search. The
`"TPTP"` result records these as `equality_resolution` steps.

```wl
TFindProof[
    "TPTP" -> "fof(bridge, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2},
    TimeConstraint -> 10
]
```

`"PremiseLimit"` caps the number of premises chosen by the ranking. The cap counts input formulas, which can each
produce several clauses. It defaults to
32. The attempt keeps the conjecture and symbol-free input records
outside that limit. It can prove a conjecture from the selected
premises. A search that exhausts a proper subset gives up, since those
premises are only part of the original problem.

For typed first-order input, MePo ranks the original formulas before
type erasure. Generated Boolean definitions, sort axioms, and arithmetic
axioms use no premise slots. The proof cites original premises by name.

The equivalent FindProof attempt is
`--fof-sup=1 --fof-sup-only=sup-mepo --fof-mepo-limit=2`.
Use the usual clausal method to run the default portfolio.

`"SetOfSupport" -> True` starts with background clauses active and
restricts generating inferences in the clausal search to those with at
least one parent descended from the negated conjecture. Use it
alongside `"AxiomRelevance"` to apply both restrictions. An exhausted
set-of-support search gives up. `"SetOfSupport" -> False` allows
inferences between background axioms. [Automatic]() uses the solver's
usual setting. An explicit Boolean runs inside the Wolfram Kernel.
The FindProof flag for the same search is `--fol-sos=2`.
Use `"SetOfSupport" -> "All"` to make every literal of each initially
active input clause eligible. Its FindProof flag is `--fol-sos=3`.
Both settings run inside the Wolfram Kernel.

```wl
TFindProof[
    "TPTP" -> StringRiffle[{
        "tff(p_type, type, p: $i > $o).",
        "tff(q_type, type, q: $i > $o).",
        "tff(fact, axiom, p(a)).",
        "tff(bridge, axiom, ! [X: $i] : (p(X) => q(X))).",
        "tff(goal, conjecture, q(a))."
    }, "\n"],
    {"Status", "UsedAxioms"},
    Method -> {
        "Clausal",
        "AxiomRelevance" -> {"SInE", "SineTolerance" -> 1, "SineDepth" -> 2, "SineGenerality" -> 0},
        "SetOfSupport" -> True
    },
    TimeConstraint -> 10
]
```

### Goal-weighted completion on TPTP input

Use `"Strategy" -> "GoalWeightedCompletion"` inside the `"Clausal"`
method to turn the clauses into equations and run completion in the
Wolfram kernel. The engine raises the priority cost of critical pairs
whose symbols fall outside the negated conjecture. The strategy shares
the typed reader and arithmetic proof path with the other clausal strategies.

```wl
TFindProof[
    "TPTP" -> "fof(eq, axiom, a = b).\nfof(noise, axiom, h(c) = c).\nfof(goal, conjecture, a = b).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion"},
    TimeConstraint -> 5
]
```
<!-- => <|"Status" -> "Theorem", "UsedAxioms" -> {"eq"}|> -->

| Setting | Default | Effect |
| --- | --- | --- |
| `"GoalWeightMode"` | `1` | `0` disables weighting, `1` weights non-goal symbols, and `2` also weights variables. Corresponds to `--tgt-sel`. |
| `"NonGoalWeight"` | `4` | Integer factor of at least two for symbols outside the goal. Corresponds to `--tgt-nongoal`. |
| `"LRS"` | [True]() | Limited Resource Strategy uses the time budget to prune the critical-pair queue. Corresponds to `--lrs`. |
| `"GoalConeRequired"` | [True]() | With goal weighting enabled, give up early if there are no goal symbols or if they cover the signature. Corresponds to `--tgt-sel-exit`. |
| `"SInE"` | [True]() | Select equations when the encoded problem exceeds the completion engine's equation capacity. `False` corresponds to `THVM_ATP_SINE=0`. |
| [MaxSteps]() | `500000` | Completion step cap, also applied to completion stages in a schedule. |

The strategy reports a theorem when it produces a refutation. A saturated
equation set or an inapplicable encoding yields `"GaveUp"`, allowing a later
stage in `"SearchSchedule"` to try the clauses directly. The `"TPTP"`
result includes the equality-encoding steps and the completion trace.

### Schedule clausal attempts in-process

Use `"SearchSchedule"` inside the `"Clausal"` method to run a sequence
of native attempts. Each stage is `{seconds, method}`. The method is
`"Clausal"` or a list starting with `"Clausal"` and containing the
stage's options. Set all search options inside the stages.

Every stage receives at most its cap or the remaining [TimeConstraint](),
whichever is smaller. Use [All]() as the cap to give a stage all the
remaining time. A stage that finishes early leaves the unused time for
later stages. A proof, a model status, or an input error ends the search.
With [Automatic]() or [Infinity]() as the total time constraint, the
schedule has 60 seconds.

The first MePo attempt below considers one premise and gives up. The
second considers two and proves the goal.

```wl
TFindProof[
    "TPTP" -> "fof(bridge, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "SearchSchedule" -> {
        {1, {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}},
        {All, {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2}}
    }},
    TimeConstraint -> 10
]
```

The same schedule form accepts Wolfram Language conjectures and axioms.
A stage with the bare `"Clausal"` method uses the library's sequential
clausal search. Every stage runs inside the Wolfram Kernel.

### Configure a single clausal attempt

`"Strategy" -> "Resolution"` runs one resolution attempt with ordered
rewriting and paramodulation. `"Strategy" -> "Superposition"` runs one
Discount-loop superposition attempt (with AVATAR enabled by default) and
accepts the same relevance, ordering, selection and splitting options.
`"Strategy" -> "GoalPredicates"` runs the `sup-pred` superposition attempt,
which selects premises that share a predicate with the goal. The latter
uses its own relevance filter.
`"Strategy" -> "FiniteModel"` runs the in-process conflict-driven clause-learning
(CDCL) finite-model finder over increasing domain sizes, returning
`"Satisfiable"` or `"CounterSatisfiable"` with a `FiniteModel` witness when a
finite countermodel exists.

`"LiteralSelection"` accepts `None`, `"Negative"`, `"Positive"`,
`"LargestNegative"`, `"LargestNegativeEquality"` (preferring negative
equalities, then largest negative literal), `"Largest"` (single largest
literal of either polarity, tie-breaking positive first, incomplete),
`"MaximalNegative"` (select a negative literal only when it is maximal),
`"AllNegativeLargest"` (select the largest negative literal only in
all-negative clauses), `"LargestNegativePreference"` (prefer negative
equalities, then largest literal of either polarity, tie-breaking negative
first, incomplete), `"MaximalComplex"` (complete Vampire `-s 10`: pick the
best literal by negative-equality, size, and negative tie-break across all
literals, selecting it if negative or falling back to all maximal literals if
positive) and `"MaximalSize"` (complete Vampire `-s 2`: pick the largest
literal across all literals, selecting it if negative or falling back to all
maximal literals if positive).
`"AVATAR" -> True` enables splitting across the search. `"AVATAR" -> "Goal"`
restricts it to input clauses and clauses derived from the goal.
`"SplitAtActivation" -> True` defers AVATAR splitting from clause generation
until a clause is selected as the given clause (after forward demodulation
and forward subsumption resolution), preventing passive junk clauses from
allocating SAT guards (matching Vampire's `sac=on`). Both
options default to `Automatic` and use the strategy's settings. Providing
either option with an automatic strategy selects `"Resolution"`.

`"DefinitionUnfolding" -> True` prunes unused propositional equivalences,
propagates ground unit clauses (traced as resolution), eliminates pure
non-equality predicates, and unfolds non-recursive function definitions
`f(X1, ..., Xn) = rhs` across the input clauses before saturation and
records every rewrite as a demodulation step, avoiding term-ordering
traps where `rhs` is heavier than `f(X1, ..., Xn)`.
`"GoalSubtermDefinitions" -> True` applies Twee goal transformation in the
clausal engine, introducing born-inter-reduced minimal-precedence unit
definitions `t = sk_k` for distinct ground compound subterms occurring in goal
clauses (including native TF0 sort-indexed equality) and folding them bottom-up
across loaded clauses via traced demodulation steps (emitted as
`introduced(definition)` leaves) so matching subterms demodulate immediately.
`"Condensation" -> True` (CLI `--fol-cond=1`) iteratively replaces a clause
by a strictly shorter factor that subsumes it, recording each reduction as a
standard factoring step.
`"BlockedClauseElimination" -> True` iteratively drops pure-literal and
first-order blocked clauses before saturation while preserving
equisatisfiability for both refutation and finite-model search.
`"GoalTier" -> False` (CLI `--fol-goal-tier=0`) disables the conjecture-ancestry
priority tier so non-conjecture axioms and goal-derived clauses compete
uniformly on weight and age.
`"SInEToAge"` (`True`, `False`, or an integer coefficient `0..255`, CLI
`--s2a=N`) computes per-symbol SInE relevance levels over the clausified
problem and postpones goal-distant clauses in the age queue by adding
`N * sineLevel` to their effective age (Vampire's `sine_to_age`).
`"SInESplitCutoff"` (`False`, `None`, or an integer cutoff `0..255`, CLI
`--fol-slsq=N`) computes per-symbol SInE levels over the preprocessed clause
set and splits passive selection into two queues (`sineLevel <= N` and
`sineLevel > N`), alternating picks 1:1 between them (Vampire's
`sine_level_split_queue`).
`"LimitedResourceStrategy" -> True` discards passive clauses estimated to
be unreachable before the time limit. `"SaturationLoop"` chooses `"Discount"`
or `"Otter"`. `"AgeWeightRatio" -> {age, weight}` sets the ratio of age
picks to weight picks.
`"BackwardSubsumptionResolution" -> True` uses each newly activated clause
to shorten existing active clauses by one-way subsumption resolution,
retiring the longer clause.
`"UnitResultingResolution"` performs unit-resulting resolution (URR)
against active unit clauses, recording standard binary resolution chains:
`"EmptyClauseOnly"` emits only direct contradictions (empty clauses), while
`True` also emits derived unit clauses.
`"DestructiveEqualityResolution" -> True` eliminates any negative equality
`X != t` where the variable `X` does not occur in `t` by substituting `t`
for `X` across the clause and retiring the original clause, recording each
step as equality resolution.
`"BinaryResolution" -> False` suppresses ordinary binary resolution so
clause-level resolution runs solely through unit-resulting resolution (as
in Vampire's `br=off` mode).
`"ReversePolarity" -> True` flips the polarity of non-equality literals
when applying `"LiteralSelection"`, matching Vampire's negative selection
numbers (`-10`, `-1002`, `-1010`).
`"KBOWeightScheme"` assigns admissible KBO symbol weights: `"Constant"`
(all weights 1, default), `"Arity"` (`arity + 1`), `"InverseArity"`,
`"AritySquared"` (`arity^2 + 1`), or `"Precedence"` (compact rank along
the symbol precedence).
`"AgeQueue"` selects how age-lane picks order passive clauses: `"FIFO"`
(insertion order, default) or `"DerivationDepth"` (Vampire's
`(derivationDepth, priority, id)` min-heap, where all input clauses have
depth 0 so light goal and hypothesis clauses activate before heavy axioms).
`"NonGoalWeightCoefficient"` sets a multiplicative priority weight on
clauses with no conjecture ancestry (from `0.1` to `400`, e.g. `2.0`,
matching Vampire's `nwc`), replacing the default additive non-goal tier
penalty.
`"ForwardDemodulation"` and `"BackwardDemodulation"` control unit-equation
rewriting (`"All"`, `"Preordered"`, or `"Off"`): `"Preordered"` restricts
demodulation to equations strictly oriented by the term ordering so
unorientable axioms such as commutativity never rewrite ground subterms
into incompatible normal forms, and `"Off"` disables that demodulation
direction.
`"ArithmeticAxioms"` controls TFA arithmetic theory axiom injection
(`"All"`, default; `"Order"`, strict total order and successor axioms
only without ring equations; or `None`, ground evaluation only, matching
Vampire's `-tha off`).
`"SortEncoding"` selects how non-monotonic TF0 sorts are protected
during sort erasure (`"Tags"`, default, using tag functions `tag_s(X)`
and fixed-point axioms `tag_s(f(Xs)) = f(Xs)`; `"Guards"`, using
Claessen-Lilliestrom-Smallbone unary guard predicates `tag_s(X)` so
variable-headed positive equalities stay bare variables under
superposition; or `"Native"`, emitting one sort-indexed equality
predicate per monomorphic sort with zero tag wrappers or guards so
retraction equations such as `j(i(X)) = X` remain unit demodulators).
`"NamingThreshold"` sets the polarity-aware Plaisted-Greenbaum
definitional clausification threshold (`Automatic` defaults to `8`,
integers `1..62` set the maximum clause product before naming a
conjunctive disjunct with a fresh auxiliary predicate, and `False`
falls back to direct distribution or full Tseitin).
`"THFComprehension" -> True` adds comprehension constants when encoding
higher-order `thf` problems with higher-order variables.

`"SetOfSupport" -> "Passive"` keeps the background input clauses in
the passive queue. Inferences still require a parent derived from the
goal. With reverse frequency precedence this reproduces the clausal
configuration of `FindProof --lane=fof-sos`.

```wl
TFindProof[
    "TPTP" -> "fof(fact, axiom, p(a)).\nfof(noise, axiom, q(a)).\nfof(goal, conjecture, p(a)).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "Strategy" -> "Resolution", "SetOfSupport" -> "Passive",
        "SymbolPrecedence" -> "ReverseFrequency"},
    TimeConstraint -> 5
]
```

### Ordering for clausal search

`"Ordering" -> "KBO"` uses the Knuth-Bendix ordering in the clausal
search. Use `"LPO"` for lexicographic path ordering.
`"SymbolPrecedence"` chooses how the ordering ranks symbols.
`"SymbolPrecedenceBoost" -> "GoalThenUnits"` ranks symbols in the
goal above others and gives symbols in unit clauses a higher rank
within each group. Each option defaults to [Automatic](), which uses
the attempt's usual setting.

```wl
TFindProof[
    "TPTP" -> StringRiffle[{
        "tff(f_type, type, f: $i > $i).",
        "tff(g_type, type, g: $i > $i).",
        "tff(a_type, type, a: $i).",
        "tff(rule, axiom, ! [X: $i] : f(g(X)) = g(f(X))).",
        "tff(fact, axiom, f(a) = a).",
        "tff(goal, conjecture, f(g(a)) = g(a))."
    }, "\n"],
    {"Status", "UsedAxioms"},
    Method -> {
        "Clausal", "AxiomRelevance" -> "SInE", "SetOfSupport" -> True,
        "Ordering" -> "LPO", "SymbolPrecedence" -> "Arity",
        "SymbolPrecedenceBoost" -> "GoalThenUnits"
    },
    TimeConstraint -> 10
]
```

The same single FindProof attempt uses
`--fof-sup=1 --fof-sup-only=sup-sine --fol-sos=2 --fol-lpo=1 --fol-sp=3 --fol-spb=3`.
An explicit clausal ordering option runs the expression input in the
Wolfram Kernel as well.

For THF input, the same native method accepts choice and definite
description. The binder `@- [X: A] : P` denotes the unique object of
type `A` satisfying `P` when exactly one exists. Its typed operator
form is `@@- @ A`. The result is unconstrained when the predicate has
zero matches or several matches.

## Methods

The possible settings of [Method]() are:

| | |
| --- | --- |
| [Automatic]() | detect the structure of the axioms, such as a group, a ring or a single-operator axiomatization, try configurations suited to it, then the `"Portfolio"` schedule (default) |
| `"Portfolio"` | four configurations: the `"Mix2"` ranking, the LPO with an automatic precedence, the `"Gt"` ranking, and `"GoalDirected"` |
| `"Completion"` | plain unfailing completion, with the `"Gt"` ranking and the Knuth-Bendix ordering (KBO) |
| `"GoalDirected"`, `"MNF"` | completion together with a search from both sides of the goal |
| `"VampirePortfolio"` | a schedule of 12 configurations modeled on the Vampire prover |
| `"VampirePortfolioCompact"` | a schedule of three configurations for short time limits |
| `"Waldmeister"`, `"WaldmeisterAuto"`, `"VampireUEQ"`, `"Twee"`, `"EProver"`, `"VampireRandom"`, `"ENIGMA"` | named equational completion configurations |
| `"Clausal"`, `"CASC"` | full multi-strategy CASC portfolio across unit equality, first-order, typed first-order, arithmetic, higher-order, and finite-model search (`"CASC"` always runs in-process) |
| `"Superposition"`, `"Resolution"`, `"AVATAR"`, `"FiniteModel"`, `"SInE"`, `"MePo"`, `"GoalPredicates"`, `"GoalWeightedCompletion"` | first-class clausal, premise-selection, and model-finding methods that work on both Wolfram Language expressions and `"TPTP" -> text`, and as stages inside `"SearchSchedule"` |
| `"SMT"` | congruence closure, for a problem without variables |
| `"VampireProcess"`, `"EproverProcess"`, `"TweeProcess"`, `"WaldmeisterProcess"` | the external prover programs |

Since [Automatic]() ends with the `"Portfolio"` schedule, it proves every theorem that `"Portfolio"` proves, given time for both. Any other setting issues the message `TFindProof::badmethod`, and [Automatic]() runs instead.

The variable `$AtpMethodPresets` lists the named configurations and schedules:

```wl
$AtpMethodPresets
```
<!-- => {"Waldmeister", "WaldmeisterAuto", "VampireUEQ", "Twee", "EProver", "VampireRandom", "ENIGMA", "Portfolio", "VampirePortfolio", "VampirePortfolioCompact", "AllPresets", "Clausal", "CASC", "Superposition", "Resolution", "AVATAR", "FiniteModel", "SInE", "MePo", "GoalPredicates", "GoalWeightedCompletion", "SMT"} -->

### Top-level clausal, model-finding, and CASC methods

The clausal and model-finding presets can be passed directly as [Method]() (or with overrides as `{name, opt -> val, ...}`) without wrapping them in `{"Clausal", "Strategy" -> ...}`:

```wl
TFindProof[r[a], {ForAll[x, Or[p[x], q[x]]], ForAll[x, Implies[p[x], r[x]]], ForAll[x, Implies[q[x], r[x]]]}, "Status", Method -> "AVATAR", TimeConstraint -> 5]
```
<!-- => "Proved" -->

```wl
TFindProof[p[b], {p[a]}, "Status", Method -> "FiniteModel", TimeConstraint -> 5]
```
<!-- => "Refuted" -->

```wl
TAtpDescribeMethod["Superposition"]
```
<!-- => <|"Engine" -> "Clausal", "Portfolio" -> False, "InProcess" -> True, "Strategy" -> "Superposition", "AVATAR" -> True, "SaturationLoop" -> "Discount", "ForwardSubsumptionResolution" -> True, "DestructiveEqualityResolution" -> True|> -->

## Named configurations

Each named configuration sets the suboptions after the defaults of a prover. [TAtpDescribeMethod]() gives them:

```wl
TAtpDescribeMethod["VampireUEQ"]
```
<!-- => <|"Ordering" -> "LPO", "AutoPrecedence" -> True, "SelectionRatio" -> 10, "UnfailingCP" -> True, "AutoMaxWeight" -> True, "BackwardSubsume" -> True, "BackwardDemod" -> True, "RHSInterreduce" -> True, "GoalDirected" -> True|> -->

The named configurations are:

| | |
| --- | --- |
| `"Waldmeister"` | the `"Mix"` ranking, KBO, an automatic precedence and Waldmeister's order of operations; see [The Waldmeister Method in THVMLink](paclet:WolframInstitute/THVMLink/tutorial/Waldmeister) |
| `"WaldmeisterAuto"` | Waldmeister's automatic mode: as `"Waldmeister"`, but critical pairs of 50 or more symbols are queued unnormalized, equations and axioms keep their sides as given, and the goal is also searched from both sides |
| `"VampireUEQ"` | LPO, an automatic precedence, a selection ratio of 10, a growing weight bound, backward simplification and a search from both sides of the goal, after the Vampire prover |
| `"Twee"` | the `"Twee"` ranking, deletion of ground-joinable and connected critical pairs, backward simplification and a growing weight bound starting at 20, after the Twee prover |
| `"EProver"` | the `"ConjSym"` ranking, KBO with the rarest symbols ranked highest, a selection ratio of 10 and a growing weight bound starting at 20, after the E prover |
| `"VampireRandom"` | LPO, an automatic precedence, a selection ratio of 10, deletion of ground-joinable critical pairs, a seeded random selection of every 32nd critical pair, the limited resource strategy and a search from both sides of the goal, after a configuration of the Vampire prover |
| `"ENIGMA"` | critical pairs ranked by a learned model, on a base of KBO with an automatic precedence |

A list with the name and suboptions changes or adds suboptions:

```wl
TAtpDescribeMethod[{"EProver", "Ordering" -> "LPO"}]
```
<!-- => <|"CriticalPairWeight" -> "ConjSym", "Ordering" -> "LPO", "AutoPrecedence" -> "Occurrence", "SelectionRatio" -> 10, "AutoMaxWeight" -> 20, "BackwardSubsume" -> True, "RHSInterreduce" -> True, "UnfailingCP" -> True, "GoalDirected" -> False|> -->

The random selection of `"VampireRandom"` is seeded, so its search is reproducible, and the suboption `"RandomSeed"` changes the seed:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms", Method -> {"VampireRandom", "RandomSeed" -> 17}, TimeConstraint -> 10]
```

## Learned ranking of critical pairs

The `"ENIGMA"` configuration ranks critical pairs with a model of how likely each is to be used in a proof, the approach of the ENIGMA (Efficient learNing-based Inference Guiding MAchine) provers. Without a model of your own, it uses a built-in logistic regression. The model is trained on proofs in four steps: prove some theorems while recording the features of each processed critical pair, label each critical pair by whether the proof uses it, train a model on the labeled features, and make the model the ranking of the configuration.

Two theorems about abelian groups:

```wl
thms = Catenate @ Lookup[AxiomaticTheory["AbelianGroupAxioms", "NotableTheorems"], {"InverseOfInverse", "InverseOfComposite"}]
```
<!-- => {ForAll[\[FormalA], OverBar[OverBar[\[FormalA]]] == \[FormalA]], ForAll[{\[FormalA], \[FormalB]}, OverBar[\[FormalA] ⊗ \[FormalB]] == OverBar[\[FormalA]] ⊗ OverBar[\[FormalB]]]} -->

[TAtpCpDataset]() proves them and records 14 features of each processed critical pair, with the label `1` for a pair used in a proof and `0` otherwise:

```wl
ds = TAtpCpDataset[thms, AxiomaticTheory["AbelianGroupAxioms"], TimeConstraint -> 5]
```
<!-- => <|"Features" -> {…36 rows of 14 features…}, "Labels" -> {…}, "FeatureNames" -> {"size_sum", "max_depth", "n_distinct_vars", "n_var_occ", "weight_add", "weight_gt", "weight_mix2", "goal_weight", "age", "top_symbol_l", "top_symbol_r", "shares_goal_sub", "orientable", "unif_measure"}, "NRows" -> 36, "NPositive" -> 14, "NProofs" -> 2|> -->

[TAtpTrainScorer]() trains a network with one hidden layer on the features, with the tensor runtime of THVMLink, and reports the area under the receiver operating characteristic curve on the training rows:

```wl
trained = TAtpTrainScorer[ds]
```
<!-- => <|"Model" -> <|"Kind" -> "MLP", "Mean" -> {…}, "InvStd" -> {…}, "W1" -> {…}, "B1" -> {…}, "W2" -> {…}, "B2" -> {…}|>, "TrainAUC" -> 0.76, "NRows" -> 36, "NPositive" -> 14, "Hidden" -> 16|> -->

[TAtpSetLearnedScorer]() makes the model the ranking of `"ENIGMA"`:

```wl
TAtpSetLearnedScorer[trained["Model"]]
```
<!-- => True -->

The configuration proves with the trained model:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms", Method -> "ENIGMA", TimeConstraint -> 10]
```

The model only reorders the queue: the configuration still selects the oldest critical pair at regular intervals, so every pair is eventually processed. <code>[TAtpSetLearnedScorer]()[[Clear]()]</code> removes the model and restores the built-in one:

```wl
TAtpSetLearnedScorer[Clear]
```
<!-- => True -->

[TAtpCpDataset]() and [TAtpTrainScorer]() also take the name of an [AxiomaticTheory]() theory and use its notable theorems. A model that reads the structure of each critical pair as a graph, rather than fixed features, is the subject of [Learned Guidance: a GNN for Critical-Pair Selection](paclet:WolframInstitute/THVMLink/tutorial/GnnGuidance).

## External prover programs

Four settings run an external prover program on the problem instead of the internal engine, when the program is installed. Each accepts both a named theorem of an [AxiomaticTheory]() theory and explicit Wolfram Language expressions (`conjecture`, `axioms`), and `"VampireProcess"`, `"EproverProcess"`, and `"TweeProcess"` also accept `"TPTP" -> text`:

| | |
| --- | --- |
| `"VampireProcess"` | the Vampire prover, in its competition mode |
| `"EproverProcess"` | the E prover, with its automatic schedule |
| `"TweeProcess"` | the Twee prover |
| `"WaldmeisterProcess"` | the Waldmeister prover |

With `"WaldmeisterProcess"`, the result is a [ProofObject](), with the steps of the external proof as its lemmas:

```wl
#| eval: false
TFindProof["InverseOfInverse", "AbelianGroupAxioms", Method -> "WaldmeisterProcess", TimeConstraint -> 10]
```
<!-- => a ProofObject summary box, logic EquationalLogic -->

With `"LiftToProofObject" -> False`, the result is an [Association]() of the steps as the program states them:

```wl
#| eval: false
TFindProof["InverseOfInverse", "AbelianGroupAxioms", Method -> "WaldmeisterProcess", "LiftToProofObject" -> False, TimeConstraint -> 10]
```
<!-- => <|"Backend" -> "SZS", "Status" -> "Proved", "Goal" -> "not(not(skC1())) = skC1()", "Axioms" -> {"x1 = and(x1,opOvertilde(k1()))", "and(x1,x2) = and(x2,x1)", "and(x1,and(x2,x3)) = and(and(x1,x2),x3)", "and(x1,not(x1)) = opOvertilde(k1())"}, "ProofDataset" -> <|{"Axiom", 1} -> <|"Statement" -> "x1 = and(x1,opOvertilde(k1()))", "Proof" -> <||>|>, …|>, "ProofLength" -> …, "RuleHistogram" -> <|…|>|> -->

`"VampireProcess"` and `"EproverProcess"` give such an [Association]() unless they are given `"LiftToProofObject" -> True`, and `"TweeProcess"` always gives one. When a program is not installed, or gives no proof, the result is a [Failure]() with the tag `"ExternalNoProof"`. The setting `"Binary"` gives the location of the program, and with `"ParseFormulas" -> True` the statements of an [Association]() are parsed into Wolfram Language expressions. The builders behind these settings are [TVampireProofObject](), [TEproverProofObject](), [TTweeProofObject]() and [TWaldmeisterProofObject](), and the conversion from the SZS (Sutcliffe-Zimmer-Schulz) output format of the provers is [TSZSDerivationToProofObject]().

`"VampireProcess"`, `"EproverProcess"` and `"TweeProcess"` accept
`"Arguments" -> {arg1, arg2, ...}`. The list replaces the built-in
flags. Each string becomes one command-line argument, and the wrapper
appends the generated problem filename. Keep the prover's proof-output
flags in the list when requesting a proof. [TimeConstraint]() still
sets the wrapper's wall-clock limit, with two seconds of grace for
Vampire and E.

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms",
    Method -> {"VampireProcess", "Arguments" -> {"--mode", "casc", "--cores", "1", "--proof", "tptp", "-t", "10"}},
    TimeConstraint -> 10
]
```

### Run an external prover on explicit expressions or TPTP text

Pass explicit Wolfram Language expressions (`TFindProof[conjecture, axioms, spec, Method -> "VampireProcess"]`) or `"TPTP" -> text` with `"VampireProcess"`, `"EproverProcess"`, or `"TweeProcess"` to run a reference prover directly. On explicit expressions, the conjecture and axioms are rendered as TPTP `fof` records, `"VampireProcess"` passes `--output_axiom_names on` so `"UsedAxioms"` maps cited proof leaves back to the input axioms, and omitting `spec` returns a [TProofObject](). On `"TPTP" -> text`, the wrapper writes the text as UTF-8 and appends the temporary filename to the argument list; use an include path supported by that prover when the text refers to other files.

```wl
#| eval: false
TFindProof[
    mortal[socrates],
    {ForAll[x, Implies[man[x], mortal[x]]], man[socrates], man[plato]},
    {"Status", "UsedAxioms"},
    Method -> "VampireProcess",
    TimeConstraint -> 5
]
```

```wl
#| eval: false
TFindProof[
    "TPTP" -> "tff(goal, conjecture, ! [X: $i] : X = X).",
    {"Status", "UsedAxioms", "TPTP"},
    Method -> "VampireProcess",
    TimeConstraint -> 5
]
```

`"Status"` gives the prover's SZS status word. `"TPTP"` gives its proof text
when the output includes an SZS proof block, and `"UsedAxioms"` gives
the names cited by the proof's `file` sources. Vampire's
`--output_axiom_names on` retains the source names. For the native route, leave
[Method]() at [Automatic]() or choose `"Clausal"`. Both settings solve
the text in the Wolfram Kernel and return a [Failure]() if the native
entry is unavailable.

For typed first-order input, the native route accepts rank-one
polymorphism with arithmetic and Boolean terms (TX1), including
Boolean type arguments, conditionals, and locally bound functions.
Polymorphic arithmetic uses ground evaluation and theory axioms
restricted to each numeric type.

The native route reads higher-order `thf` input with monomorphic types
or rank-one polymorphism. Use explicit type arguments with polymorphic
symbols, for example `id @ (list @ $i) @ X`. The native prover selects a
bounded set of type instances. `"UsedAxioms"` reports the names of the
original axioms for the instances cited in the proof. A higher-order
search that exhausts the encoding returns `"GaveUp"`.

## Suboptions

The suboptions of a configuration are:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"CriticalPairWeight"` | `"Add"`, `"Max"`, `"Ord"`, `"Gt"`, `"Mix"`, `"Mix2"`, `"Unif"`, `"Goal"`, `"Twee"`, `"ConjSym"`, `"Diversity"`, `"RelLevel"`, `"Staggered"`, `"Learned"` | how critical pairs are ranked; `"Gt"` by default, `"Learned"` by the model of `"ENIGMA"` |
| `"Ordering"` | `"KBO"`, `"LPO"` | the ordering that orients equations; LPO can orient rules whose right side repeats a variable, which KBO cannot |
| `"AutoPrecedence"` | [True](), [False](), `"Occurrence"` | choose the precedence of the symbols from the structure of the axioms, as Waldmeister does, or rank the rarest symbols highest, as Vampire and E can |
| `"Precedence"` | a list of symbols | an explicit precedence |
| `"SkolemHighest"` | [True](), [False]() | rank the constants of the goal above every operator |
| `"AxiomRelevance"` | [None](), `"Safe"`, `"Connected"`, `"SInE"`, `"MePo"` | the filter applied to the axioms. `"MePo"` is for the in-process `"Clausal"` method |
| `"PremiseLimit"` | positive integer | cap for premises ranked by the `"MePo"` selector, 32 by default |
| `"SetOfSupport"` | [Automatic](), [True](), [False](), `"All"` | restrict generating inferences to the conjecture cone. `"All"` makes every literal of initially active input clauses eligible |
| `"Ordering"` | [Automatic](), `"KBO"`, `"LPO"` | clausal term ordering |
| `"SymbolPrecedence"` | [Automatic](), `"Occurrence"`, `"Frequency"`, `"ReverseFrequency"`, `"Arity"`, `"ReverseArity"` | symbol label order, rare symbols first, common symbols first, higher or lower arity first |
| `"SymbolPrecedenceBoost"` | [Automatic](), [None](), `"Goal"`, `"Units"`, `"GoalThenUnits"` | give a higher rank to goal symbols, unit-clause symbols, or both in that order |
| `"MaxWeight"` | an integer | delete critical pairs with more symbols than this; `0` for no bound |
| `"AutoMaxWeight"` | an integer | set aside critical pairs above a growing weight bound, and process them when the queue is empty |
| `"GoalInterleave"` | an integer | select the critical pair closest to the goal once in every *n* selections |
| `"SelectionRatio"` | an integer | select the oldest critical pair once in every *n* selections |
| `"GroundJoin"` | [True](), [False]() | delete critical pairs whose ground instances all rewrite to a common term |
| `"Connectedness"` | [True](), [False]() | delete critical pairs whose sides are joined through terms smaller than their common ancestor |
| `"UnfailingCP"` | [True](), [False]() | form critical pairs with both sides of equations that cannot be oriented |
| `"RHSInterreduce"` | [True](), [False]() | simplify the right sides of rules with each new rule |
| `"CPSetInterreduce"` | [True](), [False]() | simplify the whole queue with the rules from time to time |
| `"BackwardSubsume"`, `"BackwardDemod"` | [True](), [False]() | delete older rules that a new rule subsumes, and simplify older rules with new ones |
| `"ForwardSubsume"` | [True](), [False]() | skip a new critical pair that a queued one subsumes |
| `"LRS"` | [True](), [False]() | the limited resource strategy of Vampire: delete critical pairs that cannot be reached in the time left |
| `"SetOfSupport"` | [True](), [False]() | prefer critical pairs that involve the symbols of the goal |
| `"RandomRatio"`, `"RandomSeed"` | integers | select a random critical pair once in every *n* selections, from a seeded generator |
| `"SymbolWeights"`, `"VarWeight"` | weights | the weights of the symbols and of variables in KBO |

Waldmeister's order of operations has suboptions of its own, such as `"EmissionOrder"` and `"FormationFifo"`, described in [The Waldmeister Method in THVMLink](paclet:WolframInstitute/THVMLink/tutorial/Waldmeister). Unspecified suboptions keep the defaults of the engine.

## Schedules

[TAtpSchedule]() gives the configurations a setting tries. The compact Vampire schedule:

```wl
TAtpSchedule["VampirePortfolioCompact"]
```
<!-- => {"VampireUEQ", "Twee", {"Completion", "CriticalPairWeight" -> "Mix2", "AutoPrecedence" -> True, "AutoMaxWeight" -> 20}} -->

For a problem, [Automatic]() puts the configurations it chose for the structure of the axioms before the `"Portfolio"` schedule:

```wl
TAtpSchedule[Automatic, x \[CircleTimes] y == y \[CircleTimes] x, "AbelianGroupAxioms"]
```
<!-- => {{"Completion", "CriticalPairWeight" -> "Mix", "Ordering" -> "KBO", "AutoPrecedence" -> True, "SelectionRatio" -> 51, "RHSInterreduce" -> True, "UnfailingCP" -> True, "CPSetInterreduce" -> True}, {"Completion", "CriticalPairWeight" -> "Gt", "GoalInterleave" -> 50, "AutoPrecedence" -> True}, {"Completion", "CriticalPairWeight" -> "Gt", "GoalInterleave" -> 50}, {"Completion", "CriticalPairWeight" -> "Mix2"}, {"Completion", "Ordering" -> "LPO", "AutoPrecedence" -> True}, {"Completion", "CriticalPairWeight" -> "Gt"}, "GoalDirected"} -->

For a schedule, [TAtpDescribeMethod]() gives the entries under `"Schedule"`:

```wl
TAtpDescribeMethod["VampirePortfolioCompact"]
```
<!-- => <|"Schedule" -> {"VampireUEQ", "Twee", {"Completion", "CriticalPairWeight" -> "Mix2", "AutoPrecedence" -> True, "AutoMaxWeight" -> 20}}|> -->

A schedule shares the [TimeConstraint]() of [TFindProof]() among its entries: each entry gets the time left in proportion to its weight among the entries left. The weight of an entry is 1, doubled for each of the first *n* entries with the option <code>[PortfolioFrontLoad]() -> *n*</code>, whose default is 1, and multiplied by *w* for an entry <code>{*name*, …, "ScheduleShare" -> *w*}</code>. <code>[PortfolioFrontLoad]() -> 0</code> shares the time equally among plain entries. With the default <code>[TimeConstraint]() -> [Infinity]()</code>, each entry gets 60 seconds per unit of weight. The option [MaxSteps]() bounds the number of critical pairs a configuration processes; its default, [Automatic](), is 200000, 500000 for the `"Waldmeister"` configuration, and for `"WaldmeisterAuto"` as many as its slice of the time allows.

## More configurations

### Deleting redundant critical pairs

The redundancy criteria of Twee, together with backward simplification and a weight bound, keep the queue small over a long completion, at some cost for each step:

```wl
TFindProof["InverseOfComposite", "AbelianGroupAxioms", Method -> {"Completion", "GroundJoin" -> True, "Connectedness" -> True, "BackwardSubsume" -> True, "BackwardDemod" -> True, "AutoMaxWeight" -> 20}, TimeConstraint -> 10]
```

### Combinators

The axioms of combinatory logic have right sides that repeat a variable, such as the rule of the combinator `s`, which needs LPO. With application written as [CenterDot](), `s k k` behaves as the identity:

```wl
TFindProof[ForAll[x, ((s \[CenterDot] k) \[CenterDot] k) \[CenterDot] x == x], {ForAll[{x, y, z}, ((s \[CenterDot] x) \[CenterDot] y) \[CenterDot] z == (x \[CenterDot] z) \[CenterDot] (y \[CenterDot] z)], ForAll[{x, y}, (k \[CenterDot] x) \[CenterDot] y == x]}, Method -> {"Completion", "Ordering" -> "LPO", "AutoPrecedence" -> True, "CriticalPairWeight" -> "Add"}, TimeConstraint -> 10]
```
