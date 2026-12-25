---
Template: TechNote
Name: AtpMethods
Title: 6. Methods and Presets for TFindProof
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/AtpMethods
Keywords: [theorem proving, ATP, Method, preset, portfolio, completion, superposition, resolution, AVATAR, literal selection, Waldmeister, Vampire, Twee, EProver, SInE, MePo, AutoPrecedence, GoalDirected, ENIGMA]
RelatedGuides: [THVMLink]
RelatedTutorials: [ATP, ProofShortening, CASCBenchmarks, Waldmeister, GnnGuidance, SMT, TPTPImport, Disproof]
---

[TFindProof]() has two proof engines. Completion turns the equations of a theory into rewrite rules, ranking the critical pairs (CPs) waiting in its queue and orienting equations with a term ordering; it is the engine for equational theories. The clausal engine reasons by resolution and superposition over clauses, so it handles quantifiers, connectives and predicates as well as equations, and it is the engine for problems given as TPTP (Thousands of Problems for Theorem Provers) text. The [Method]() option chooses the engine and its settings. A setting takes one of these forms:

| | |
| --- | --- |
| <code>[Method]() -> [Automatic]()</code> | a schedule chosen from the structure of the axioms (default) |
| <code>[Method]() -> "*name*"</code> | a named configuration or schedule, such as `"Waldmeister"`, `"Portfolio"` or `"Superposition"` |
| <code>[Method]() -> {"*name*", *opt* -> *val*, …}</code> | a named configuration with some suboptions changed |
| <code>[Method]() -> {"Completion", *opt* -> *val*, …}</code> | a single completion configuration with explicit suboptions |
| <code>[Method]() -> {"Clausal", *opt* -> *val*, …}</code> | a single clausal attempt with explicit suboptions |

These functions show what a setting does and support the learned configuration:

| | |
| --- | --- |
| <code>[TAtpSchedule]()[*method*]</code> | the configurations a setting tries in turn |
| <code>[TAtpDescribeMethod]()[*method*]</code> | the suboptions a setting resolves to |
| <code>[TRelevantAxioms]()[*conjecture*, *axioms*]</code> | the axioms kept and dropped by the relevance filter |
| <code>[TAtpCpDataset]()[*conjectures*, *axioms*]</code> | features of the critical pairs of proofs, labeled by their use in the proofs |
| <code>[TAtpTrainScorer]()[*dataset*]</code> | train a model that ranks critical pairs |
| <code>[TAtpSetLearnedScorer]()[*model*]</code> | make *model* the ranking of the `"ENIGMA"` configuration |

## Methods

The possible settings of [Method]() are:

| | |
| --- | --- |
| [Automatic]() | detect the structure of the axioms, such as a group, a ring or a single-operator axiomatization, try configurations suited to it, then the `"Portfolio"` schedule (default) |
| `"Portfolio"` | four completion configurations: the `"Mix2"` ranking, the lexicographic path ordering (LPO) with an automatic precedence, the `"Gt"` ranking, and `"GoalDirected"` |
| `"Completion"` | plain unfailing completion, with the `"Gt"` ranking and the Knuth-Bendix ordering (KBO) |
| `"GoalDirected"`, `"MNF"` | completion together with a search from both sides of the goal |
| `"Waldmeister"`, `"WaldmeisterAuto"`, `"VampireUEQ"`, `"Twee"`, `"EProver"`, `"VampireRandom"`, `"ENIGMA"` | named completion configurations, modeled on other provers |
| `"VampirePortfolio"` | a schedule of 12 completion configurations modeled on the Vampire prover |
| `"VampirePortfolioCompact"` | a schedule of three completion configurations for short time limits |
| `"AllPresets"` | the `"Waldmeister"`, `"VampireUEQ"`, `"Twee"` and `"EProver"` configurations in turn |
| `"Clausal"`, `"CASC"` | the clausal portfolio of the CADE (Conference on Automated Deduction) ATP (automated theorem proving) System Competition (CASC): unit equality, first-order, typed first-order with arithmetic, higher-order and finite-model search |
| `"Superposition"`, `"Resolution"`, `"AVATAR"`, `"FiniteModel"`, `"SInE"`, `"MePo"`, `"GoalPredicates"`, `"GoalWeightedCompletion"` | single clausal attempts |
| `"SMT"` | congruence closure, for a problem without variables |
| `"VampireProcess"`, `"EproverProcess"`, `"TweeProcess"`, `"WaldmeisterProcess"` | the external prover programs |

Since [Automatic]() ends with the `"Portfolio"` schedule, it proves every theorem that `"Portfolio"` proves, given time for both. Any other setting issues the message `TFindProof::badmethod`, and [Automatic]() runs instead.

The variable `$AtpMethodPresets` lists the named configurations and schedules:

```wl
$AtpMethodPresets
```
<!-- => {"Waldmeister", "WaldmeisterAuto", "VampireUEQ", "Twee", "EProver", "VampireRandom", "ENIGMA", "Portfolio", "VampirePortfolio", "VampirePortfolioCompact", "AllPresets", "Clausal", "CASC", "Superposition", "Resolution", "AVATAR", "FiniteModel", "SInE", "MePo", "GoalPredicates", "GoalWeightedCompletion", "SMT"} -->

## Completion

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

The axioms of `"WolframAxioms"` use a single operator, and the commutativity of that operator is an equation that cannot be oriented. A configuration that proves it searches from both sides of the goal, orients equations with the LPO, ranks the constants of the goal above every operator, ranks critical pairs by their size alone and forms critical pairs with both sides of equations that cannot be oriented:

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

### Named configurations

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

### Suboptions of completion

The suboptions of a completion configuration are:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"CriticalPairWeight"` | `"Add"`, `"Max"`, `"Ord"`, `"Gt"`, `"Mix"`, `"Mix2"`, `"Unif"`, `"Goal"`, `"Twee"`, `"ConjSym"`, `"Diversity"`, `"RelLevel"`, `"Staggered"`, `"Learned"` | how critical pairs are ranked; `"Gt"` by default, `"Learned"` by the model of `"ENIGMA"` |
| `"Ordering"` | `"KBO"`, `"LPO"` | the ordering that orients equations; LPO can orient rules whose right side repeats a variable, which KBO cannot |
| `"AutoPrecedence"` | [True](), [False](), `"Occurrence"` | choose the precedence of the symbols from the structure of the axioms, as Waldmeister does, or rank the rarest symbols highest, as Vampire and E can |
| `"Precedence"` | a list of symbols | an explicit precedence |
| `"SkolemHighest"` | [True](), [False]() | rank the constants of the goal above every operator |
| `"AxiomRelevance"` | [None](), `"Safe"`, `"Connected"`, `"SInE"` | the filter applied to the axioms |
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

### Schedules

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

### Learned ranking of critical pairs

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

[TAtpCpDataset]() and [TAtpTrainScorer]() also take the name of an [AxiomaticTheory]() theory and use its notable theorems. A graph neural network (GNN), a model that reads the structure of each critical pair as a graph rather than as fixed features, is the subject of [Learned Guidance: a GNN for Critical-Pair Selection](paclet:WolframInstitute/THVMLink/tutorial/GnnGuidance).

## Clausal search

The clausal engine saturates a set of clauses: it repeatedly selects a clause from a passive queue, derives its conclusions with the active clauses, and simplifies and deletes redundant clauses, until it derives the empty clause or no clause is left. It takes Wolfram Language expressions, written out as TPTP formulas, or TPTP text given as `"TPTP" -> text`.

`"Clausal"` and `"CASC"` run the whole clausal portfolio, which chooses its attempts from the kind of problem. Every clausal setting runs in the Wolfram Kernel, through the THVMLink library, with one exception: on Wolfram Language expressions, `"Clausal"` without suboptions, or with `"ForwardSubsumptionResolution"` alone, runs FindProof, the clausal prover program the paclet ships for Linux and macOS, whose location `$AtpClausalProver` gives.

### Single attempts

A clausal preset runs one attempt of the portfolio:

| | |
| --- | --- |
| `"Superposition"` | a superposition attempt in the Discount loop, with AVATAR splitting, forward subsumption resolution and destructive equality resolution |
| `"Resolution"` | a resolution attempt with ordered rewriting and paramodulation, and forward subsumption resolution |
| `"AVATAR"` | as `"Superposition"`, splitting each clause when it is selected rather than when it is derived |
| `"FiniteModel"` | a search for a finite model over increasing domain sizes, by conflict-driven clause learning (CDCL) |
| `"SInE"`, `"MePo"` | the clausal attempt on the premises chosen by SInE or by MePo |
| `"GoalPredicates"` | superposition on the premises that share a predicate with the goal |
| `"GoalWeightedCompletion"` | the clauses written as equations, then completion that ranks last the critical pairs with symbols outside the goal |

A case split, which the equational methods cannot make:

```wl
TFindProof[r[a], {ForAll[x, Or[p[x], q[x]]], ForAll[x, Implies[p[x], r[x]]], ForAll[x, Implies[q[x], r[x]]]}, "Status", Method -> "AVATAR", TimeConstraint -> 5]
```
<!-- => "Proved" -->

`"FiniteModel"` refutes a conjecture with a countermodel:

```wl
TFindProof[p[b], {p[a]}, "Status", Method -> "FiniteModel", TimeConstraint -> 5]
```
<!-- => "Refuted" -->

[TAtpDescribeMethod]() gives the suboptions a preset sets:

```wl
TAtpDescribeMethod["Superposition"]
```
<!-- => <|"Engine" -> "Clausal", "Portfolio" -> False, "InProcess" -> True, "Strategy" -> "Superposition", "AVATAR" -> True, "SaturationLoop" -> "Discount", "ForwardSubsumptionResolution" -> True, "DestructiveEqualityResolution" -> True|> -->

<code>{"*preset*", *opt* -> *val*, …}</code> changes or adds suboptions, and <code>{"Clausal", "Strategy" -> *strategy*, *opt* -> *val*, …}</code> spells out an attempt in full. Given without a `"Strategy"`, the suboptions of the search loop, of inferences and splitting, of simplification and of preprocessing below, and `"LiteralSelection"`, `"ReversePolarity"` and `"KBOWeightScheme"`, run a `"Resolution"` attempt; `"ForwardSubsumptionResolution"`, `"NamingThreshold"` and the suboptions of premises, symbol precedence and typed input leave the choice of attempt as it is.

### Selecting premises

`Method -> {"Clausal", "AxiomRelevance" -> "SInE"}` runs the clausal attempt on the premises that SInE reaches from the goal by following shared symbols. For typed first-order input, it selects the original formulas before their types are erased. Use `{"SInE", "SineTolerance" -> 3, "SineDepth" -> 2, "SineGenerality" -> 8}` as the value of `"AxiomRelevance"` to tune the relative trigger tolerance, the propagation depth and the unconditional frequency threshold. A depth of 0 continues to closure, and a tolerance of [Infinity]() lets every symbol of a formula trigger it. `"FormulaSInEIncluded" -> True` keeps every formula of the main problem as a seed and prunes only the formulas pulled in by `include(...)` directives, as Vampire's `ss=included` does. The FindProof flags for the same attempt are `--fof-sup=1 --fof-sup-only=sup-sine` with `--formula-sine-tolerance`, `--formula-sine-depth`, `--formula-sine-generality` and `--formula-sine-included`.

`Method -> {"Clausal", "AxiomRelevance" -> "MePo"}` ranks the input formulas by the symbols they share with the goal, giving rare symbols more weight, then uses the symbols of the selected formulas to guide the next round. `"PremiseLimit"`, 32 by default, caps the number of premises chosen; it counts input formulas, each of which can give several clauses. The conjecture and formulas without symbols are kept outside the limit, and so are, for typed input, the generated Boolean definitions, sort axioms and arithmetic axioms. An attempt that saturates a proper subset of the premises gives up, since those premises are only part of the problem. The FindProof flags are `--fof-sup=1 --fof-sup-only=sup-mepo --fof-mepo-limit=2`.

Both attempts derive equality resolvents from compound disequalities in the selected input before the main search, and the `"TPTP"` result records them as `equality_resolution` steps:

```wl
TFindProof[
    "TPTP" -> "fof(bridge, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2},
    TimeConstraint -> 10
]
```

`"SetOfSupport" -> True` starts with the background clauses active and allows only inferences with at least one parent descended from the negated conjecture; an exhausted search then gives up. `"All"` also makes every literal of the initially active clauses eligible, and `"Passive"` keeps the background clauses in the passive queue while still requiring a parent derived from the goal. [False]() allows inferences between background axioms, and [Automatic]() uses the attempt's usual setting. The FindProof flags are `--fol-sos=2` for [True]() and `--fol-sos=3` for `"All"`. Premise selection and the set of support combine:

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

With reverse frequency precedence, the passive set of support reproduces the attempt of `FindProof --lane=fof-sos`:

```wl
TFindProof[
    "TPTP" -> "fof(fact, axiom, p(a)).\nfof(noise, axiom, q(a)).\nfof(goal, conjecture, p(a)).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "Strategy" -> "Resolution", "SetOfSupport" -> "Passive",
        "SymbolPrecedence" -> "ReverseFrequency"},
    TimeConstraint -> 5
]
```

### Ordering and literal selection

`"Ordering"` chooses the Knuth-Bendix ordering (`"KBO"`) or the lexicographic path ordering (`"LPO"`) for the clauses. `"SymbolPrecedence"` chooses how the ordering ranks symbols, and `"SymbolPrecedenceBoost" -> "GoalThenUnits"` ranks the symbols of the goal above the others and, within each group, gives the symbols of unit clauses a higher rank:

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

The same attempt in FindProof is `--fof-sup=1 --fof-sup-only=sup-sine --fol-sos=2 --fol-lpo=1 --fol-sp=3 --fol-spb=3`.

A clause takes part in inferences through its selected literals, or through its maximal literals when none is selected. `"LiteralSelection"` chooses them:

| Value | Selected literals |
| --- | --- |
| [None]() | none: the maximal literals take part |
| `"Negative"` | the first negative literal |
| `"Positive"` | the first positive literal |
| `"LargestNegative"` | the largest negative literal |
| `"LargestNegativeEquality"` | a negative equality, else the largest negative literal |
| `"Largest"` | the largest literal of either sign, positive on ties (incomplete) |
| `"MaximalNegative"` | a negative literal, only when it is maximal |
| `"AllNegativeLargest"` | the largest negative literal, only in a clause whose literals are all negative |
| `"LargestNegativePreference"` | a negative equality, else the largest literal of either sign, negative on ties (incomplete) |
| `"MaximalComplex"` | Vampire's selection 10: the best literal by negative equality, size and sign, selected when negative, else all maximal literals |
| `"MaximalSize"` | Vampire's selection 2: the largest literal, selected when negative, else all maximal literals |

`"ReversePolarity" -> True` flips the sign of predicate literals for selection, as Vampire's negative selection numbers (`-10`, `-1002`, `-1010`) do.

### Suboptions of a clausal attempt

#### Shorter proofs

Use <code>[Method]() -> {"Clausal", "ShortenProof" -> [True]()}</code> to keep the default portfolio and shorten unit equality proofs as the library writes them. For example, a rewrite may cite the original equation directly when a separate step would only reverse the equation. The library can also skip intermediate equalities if an earlier rule proves the later step directly. The search and proof output share one [TimeConstraint]().

The `"GoalWeightedCompletion"` strategy also accepts this setting. A single `"rw"` record can rewrite disjoint occurrences on both sides of the goal. To compare certificates or spend extra time on an existing [ProofObject](), see [Shortening Equational Proofs](paclet:WolframInstitute/THVMLink/tutorial/ProofShortening).

| Suboption | Default | Effect |
| --- | --- | --- |
| `"ShortenProof"` | [Automatic]() | [True]() enables shortening for this call and [False]() disables it. [Automatic]() follows `THVM_ATP_PROOF_SHORTEN`, which defaults to off. |

With a schedule, set the option inside each stage that should shorten its proof. The result can have the same number of records if no shortcut applies. The number of records in `"ProofSteps"` counts each inference once, even when it rewrites several occurrences.

#### Search and inference settings

| Suboption | Values | Effect |
| --- | --- | --- |
| `"Strategy"` | `"Resolution"`, `"Superposition"`, `"GoalPredicates"`, `"FiniteModel"`, `"GoalWeightedCompletion"` | the kind of attempt |
| `"SaturationLoop"` | `"Discount"`, `"Otter"` | simplify with the active clauses only (Discount), or with the passive clauses too (Otter) |
| `"AgeWeightRatio"` | `{age, weight}` | the ratio of picks of the oldest passive clause to picks of the lightest |
| `"AgeQueue"` | `"FIFO"`, `"DerivationDepth"` | order the age picks by insertion, or by derivation depth as Vampire does, so light input clauses come before heavy axioms |
| `"NonGoalWeightCoefficient"` | a number from `0.1` to `400` | multiply the weight of clauses not descended from the conjecture, as Vampire's `nwc` does |
| `"GoalTier"` | [True](), [False]() | give clauses descended from the conjecture priority over the others; [False]() lets them compete on weight and age alone |
| `"LimitedResourceStrategy"` | [True](), [False]() | discard passive clauses that cannot be reached before the time limit |
| `"SInEToAge"` | [True](), [False](), an integer from `0` to `255` | add *n* times the SInE level of a clause to its age, postponing clauses far from the goal (Vampire's `s2a`) |
| `"SInESplitCutoff"` | [False](), an integer from `0` to `255` | alternate passive picks between clauses at SInE level at most *n* and the rest (Vampire's `slsq`) |

Inferences and splitting:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"BinaryResolution"` | [True](), [False]() | [False]() leaves resolution to unit-resulting resolution, as Vampire's `br=off` does |
| `"UnitResultingResolution"` | [False](), `"EmptyClauseOnly"`, [True]() | resolve a clause against active unit clauses down to the empty clause only, or down to a unit clause as well |
| `"AVATAR"` | [False](), [True](), `"Goal"` | split clauses into components that share no variables and choose a branch with a Boolean satisfiability (SAT) solver; `"Goal"` splits only input clauses and clauses derived from the goal |
| `"SplitAtActivation"` | [True](), [False]() | split a clause when it is selected, after its simplification, rather than when it is derived (Vampire's `sac=on`) |

Simplification:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"ForwardSubsumptionResolution"` | [False](), [True](), `"Discount"` | shorten a new or selected clause by one-way subsumption resolution with an active clause; `"Discount"` only in Discount attempts |
| `"BackwardSubsumptionResolution"` | [True](), [False]() | shorten active clauses with a newly activated clause |
| `"ForwardDemodulation"`, `"BackwardDemodulation"` | `"All"`, `"Preordered"`, `"Off"` | rewrite with unit equations; `"Preordered"` uses only the equations the ordering orients, so commutativity never rewrites ground terms |
| `"DestructiveEqualityResolution"` | [True](), [False]() | remove a literal `X != t`, with `X` not in `t`, by substituting `t` for `X` in the rest of the clause |
| `"Condensation"` | [True](), [False]() | replace a clause by a shorter factor that subsumes it |
| `"ForwardGroundJoinability"` | [True](), [False]() | delete a new equation whose ground instances the active equations all join |

Preprocessing:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"DefinitionUnfolding"` | [True](), [False]() | before saturation, prune unused propositional equivalences, propagate ground unit clauses, eliminate pure predicates and unfold non-recursive function definitions |
| `"GoalSubtermDefinitions"` | [True](), [False]() | name each ground compound subterm of the goal by a fresh constant, as Twee's goal transformation does, so matching subterms rewrite at once |
| `"BlockedClauseElimination"` | [True](), [False]() | drop pure and blocked clauses before saturation |
| `"NamingThreshold"` | [Automatic](), an integer from `1` to `62`, [False]() | the clause count above which clausification names a subformula by a fresh predicate; [Automatic]() is 8, and [False]() never names |

A suboption left unset keeps the attempt's usual setting. The premise suboptions `"AxiomRelevance"`, `"PremiseLimit"`, `"SetOfSupport"` and `"FormulaSInEIncluded"`, the ordering suboptions `"Ordering"`, `"SymbolPrecedence"` (`"Occurrence"`, `"Frequency"`, `"ReverseFrequency"`, `"Arity"`, `"ReverseArity"`), `"SymbolPrecedenceBoost"` ([None](), `"Goal"`, `"Units"`, `"GoalThenUnits"`) and `"KBOWeightScheme"` (`"Constant"`, `"Arity"`, `"InverseArity"`, `"AritySquared"`, `"Precedence"`), and `"LiteralSelection"` and `"ReversePolarity"` are described above; the suboptions for typed and higher-order input are described below.

### Goal-weighted completion on TPTP input

Use `"Strategy" -> "GoalWeightedCompletion"` inside the `"Clausal"` method to turn the clauses into equations and run completion in the Wolfram Kernel. The engine raises the cost of critical pairs whose symbols fall outside the negated conjecture. The strategy shares the typed reader and arithmetic proof path with the other clausal strategies:

```wl
TFindProof[
    "TPTP" -> "fof(eq, axiom, a = b).\nfof(noise, axiom, h(c) = c).\nfof(goal, conjecture, a = b).",
    {"Status", "UsedAxioms"},
    Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion"},
    TimeConstraint -> 5
]
```
<!-- => <|"Status" -> "Theorem", "UsedAxioms" -> {"eq"}|> -->

It takes these suboptions:

| Suboption | Default | Effect |
| --- | --- | --- |
| `"GoalWeightMode"` | `1` | `0` disables the weighting, `1` weights symbols outside the goal, and `2` also weights variables |
| `"NonGoalWeight"` | `4` | the factor, at least 2, for symbols outside the goal |
| `"LRS"` | [True]() | the limited resource strategy: use the time budget to prune the critical-pair queue |
| `"GoalConeRequired"` | [True]() | with goal weighting, give up at once when the goal has no symbols or its symbols cover the signature |
| `"SInE"` | [True]() | select equations when the encoded problem exceeds the capacity of the completion engine |
| `"ShortenProof"` | [Automatic]() | apply the same proof output setting as for other clausal strategies |
| [MaxSteps]() | `500000` | the cap on completion steps, also applied to completion stages of a schedule |

The strategy reports a theorem when it derives a refutation. A saturated set of equations, or a problem the encoding does not apply to, gives `"GaveUp"`, so that a later stage of a `"SearchSchedule"` can try the clauses directly. The `"TPTP"` result includes the steps of the equality encoding and the completion trace.

### Schedules of clausal attempts

`"SearchSchedule"` inside the `"Clausal"` method runs a sequence of attempts. Each stage is `{seconds, method}`, where the method is `"Clausal"` or a list that starts with `"Clausal"` and holds the stage's suboptions; every search suboption goes inside a stage. A stage gets at most its cap or the time left of the [TimeConstraint](), whichever is smaller, and [All]() as the cap gives it all the time left. A stage that finishes early leaves its unused time to the later ones, and a proof, a model or an input error ends the search. With [Automatic]() or [Infinity]() as the time constraint, the schedule has 60 seconds.

The first MePo attempt below considers one premise and gives up; the second considers two and proves the goal:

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

A schedule accepts Wolfram Language conjectures and axioms as well. A stage with the bare `"Clausal"` method runs the library's sequential clausal portfolio, and every stage runs in the Wolfram Kernel.

### Typed and higher-order input

For typed first-order input, the clausal engine accepts rank-one polymorphism with arithmetic and Boolean terms (TX1), including Boolean type arguments, conditionals and locally bound functions. Polymorphic arithmetic uses ground evaluation and theory axioms restricted to each numeric type. Three suboptions concern typed input:

| Suboption | Values | Effect |
| --- | --- | --- |
| `"ArithmeticAxioms"` | `"All"`, `"Order"`, [None]() | add the arithmetic theory axioms, only those of the strict order and the successor, or none, evaluating ground terms alone (Vampire's `-tha off`) |
| `"SortEncoding"` | `"Tags"`, `"Guards"`, `"Native"` | how sorts are erased: by tag functions with axioms `tag_s(f(Xs)) = f(Xs)`, by unary guard predicates (the encoding of Claessen, Lilliestrom and Smallbone), or by one equality predicate per sort, which keeps retraction equations such as `j(i(X)) = X` as unit rewrite rules |
| `"THFComprehension"` | [True](), [False]() | add comprehension constants when encoding higher-order problems with higher-order variables |

The engine reads higher-order `thf` input with monomorphic types or rank-one polymorphism. Give polymorphic symbols explicit type arguments, for example `id @ (list @ $i) @ X`; the prover selects a bounded set of type instances, and `"UsedAxioms"` names the original axioms of the instances a proof cites. A higher-order search that exhausts its encoding returns `"GaveUp"`. The input may use choice and definite description: the binder `@- [X: A] : P` denotes the unique object of type `A` that satisfies `P` when there is exactly one, and its typed operator form is `@@- @ A`. When no object or several objects satisfy `P`, the result is unconstrained.

### Following Vampire's search

The clausal engine can repeat a search of the Vampire prover clause for clause: given one of Vampire's strategies, it selects the clauses Vampire selects, in Vampire's order, and derives the same conclusions. Four modes of the FindProof program do this, each porting one part of Vampire 5.0.1. They serve to compare the two provers: no [Method]() setting turns them on, and the portfolio does not use them.

| FindProof flag | The part of the search that follows Vampire |
| --- | --- |
| `--fol-vpp=1` | the preprocessing: unused predicate definition removal, function definition elimination and equality resolution with deletion, numbering the clauses as Vampire does |
| `--fol-vq=1` | the passive queue: the balance of age and weight picks, the clause weights and their ties, and the literal ordering |
| `--fol-vavatar=1` | AVATAR: the names of the split components, the SAT solver (the MiniSat that Vampire bundles, under its model minimizer) and the model updates |
| `--fol-vgen=1` | the generating inferences: partners in Vampire's order, through its substitution trees, the order of its rules, the layout and numbering of each conclusion, and the simplification of a selected clause |

Each option of a Vampire strategy string has a FindProof flag. On the Boolean algebra problem `BOO017-1` of the TPTP library, under Vampire's competition strategy for it (`dis+1003_16_to=lpo:prc=on:fde=unused:erd=off:bce=on:nwc=2:cond=fast:doe=on:av=off`), this run of the FindProof program the paclet ships, with the environment variable `TPTP` naming the library's directory for the problem's `include`, selects Vampire's 372 clauses in Vampire's order and derives its 1,646 conclusions in the same order:

```wl
#| eval: false
RunProcess[
    {$AtpClausalProver, "--szs", "--wall=20", "--fof-sup=3", "--fof-sup-only=env",
        "--fol-vq=1", "--fol-vgen=1", "--fol-prc=1", "--fol-drc=1", "--fol-doe=1", "--fol-hyp-goal=0",
        "--fol-sup=1", "--fol-discount=1", "--fol-avatar=0", "--fol-awr=1:16", "--fol-age-depth=1",
        "--fol-lpo=1", "--fol-cond=1", "--fol-nwc=2", "--fol-select=12", "--fol-sp=1", "--fol-fsr=1",
        "--fol-bd=2", "--fol-bs=0", "BOO017-1.p"},
    "StandardOutput",
    ProcessEnvironment -> Join[GetEnvironment[], <|"THVM_FOL_BCE" -> "1"|>]
]
```

With the environment variable `THVM_FOL_TRACE_GIVEN` set to `"1"`, FindProof prints each clause it selects, on its standard error, in the layout of Vampire's `--show_active on`, so that the two traces can be compared line by line. Exact agreement is not reachable on every problem: some of Vampire's choices depend on the memory addresses and creation order of its shared terms.

## External prover programs

Four settings run an external prover program on the problem instead of the internal engines, when the program is installed. Each accepts both a named theorem of an [AxiomaticTheory]() theory and explicit Wolfram Language expressions (`conjecture`, `axioms`), and `"VampireProcess"`, `"EproverProcess"` and `"TweeProcess"` also accept `"TPTP" -> text`:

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

`"VampireProcess"` and `"EproverProcess"` give such an [Association]() unless they are given `"LiftToProofObject" -> True`, and `"TweeProcess"` always gives one. When a program is not installed, the setting issues a message, such as `TVampireProof::novamp`, and returns a [Failure](); when the program runs without finding a proof, the result is a [Failure]() with the tag `"ExternalNoProof"`. The setting `"Binary"` gives the location of the program, and with `"ParseFormulas" -> True` the statements of an [Association]() are parsed into Wolfram Language expressions. The builders behind these settings are [TVampireProofObject](), [TEproverProofObject](), [TTweeProofObject]() and [TWaldmeisterProofObject](), and the conversion from the SZS (Sutcliffe-Zimmer-Schulz) output format of the provers is [TSZSDerivationToProofObject]().

`"VampireProcess"`, `"EproverProcess"` and `"TweeProcess"` accept `"Arguments" -> {arg1, arg2, ...}`, which replaces the built-in flags. Each string becomes one command-line argument, and the wrapper appends the name of the generated problem file. Keep the prover's proof-output flags in the list when requesting a proof. [TimeConstraint]() still sets the wrapper's wall-clock limit, with two seconds of grace for Vampire and E:

```wl
TFindProof["InverseOfInverse", "AbelianGroupAxioms",
    Method -> {"VampireProcess", "Arguments" -> {"--mode", "casc", "--cores", "1", "--proof", "tptp", "-t", "10"}},
    TimeConstraint -> 10
]
```

### Run an external prover on explicit expressions or TPTP text

Pass explicit Wolfram Language expressions (<code>[TFindProof]()[*conjecture*, *axioms*, *spec*, [Method]() -> "VampireProcess"]</code>) or `"TPTP" -> text` with `"VampireProcess"`, `"EproverProcess"` or `"TweeProcess"` to run a reference prover directly. Explicit expressions are rendered as TPTP `fof` records; `"VampireProcess"` passes `--output_axiom_names on`, so that `"UsedAxioms"` maps the cited proof leaves back to the input axioms, and omitting *spec* returns a [TProofObject](). With `"TPTP" -> text`, the wrapper writes the text as UTF-8 (8-bit Unicode Transformation Format) and appends the temporary file name to the arguments; use an include path the prover supports when the text refers to other files.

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

`"Status"` gives the prover's SZS status word, `"TPTP"` its proof text when the output includes an SZS proof block, and `"UsedAxioms"` the names cited by the proof's `file` sources. For the native route on TPTP text, leave [Method]() at [Automatic]() or choose `"Clausal"`: both solve the text in the Wolfram Kernel, and return a [Failure]() if the native entry is unavailable.
