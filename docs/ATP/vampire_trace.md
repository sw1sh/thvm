# Aligning the clausal engine with Vampire's given-clause stream

How to compare the clausal engine (`src/fol/sat.c`) with Vampire 5.0.1
activation by activation, and the knobs that bring its input clauses,
passive container, literal selection and AVATAR to Vampire's.

## The two traces

Vampire prints each clause it activates with `--show_active on`; add
`--proof_extra free` for the age, weight, `wCS` (the weight the queue
sorts by), the number of selected literals and the goal flag. Run the
winning strategy of a `--mode casc` run alone through `--decode`, with the
instruction limit `:i=N` dropped from the string (a trace's printing
spends the budget):

```
vampire --decode '<strategy>' --show_active on --proof_extra free -p off PROBLEM.p
```

`--show_preprocessing on` adds the clause set the saturation starts from,
one `[PP] final: N. <clause>` line per clause.

`THVM_FOL_TRACE_GIVEN=1` makes the clausal engine print its activations in
the same layout, on stderr, with the selected literals first, the AVATAR
guards after `<-`, the rule and parents, then
`{id,step,nSel,w,a,pri,goal}`. One configuration at a time:

```
THVM_FOL_TRACE_GIVEN=1 bin/FindProof --szs --wall=30 --fof-sup=3 --fof-sup-only=env --fol-sup=1 ... PROBLEM.p
```

## The aligner

`tools/vampire_align/align.py VAMPIRE_TRACE THVM_TRACE [--show N] [--json OUT]`
reads both and compares the clauses up to variable renaming and literal
order: each equality is oriented and the literals sorted by a key blind to
variable names, then the variables are renamed in order of first
occurrence. It reports:

- the matching prefix, and the prefix over which both activated the same
  multiset of clauses in any order;
- how many of Vampire's activated clauses thvm activated within as many
  steps, and the overlap of the two sets;
- inside the prefix, activations whose selected literals differ;
- the first divergence, with each side's metadata and where the other
  prover activated that clause.

Where literals of equal key leave the renaming open, or an equality's two
sides have the same key (`X0 = X1`), the canonical form is the least
rendering over those choices.

`align.py --input VAMPIRE_TRACE THVM_TRACE` compares the initial clause
sets instead: Vampire's `[PP] final:` lines against the `[TP] final:`
lines `THVM_FOL_TRACE_GIVEN=1` prints for each input clause the engine
receives (numbered as Vampire numbers them under the preprocessing
below), as multisets with repeated literals dropped, then both in clause
number order.

## The creation order

Vampire's `--show_new on` prints each clause as it is built, numbered,
before any simplification; `THVM_FOL_TRACE_NEW=1` prints the engine's
conclusions as `[TN] new:` lines when they enter forward simplification.
`tools/vampire_align/align_new.py VAMPIRE_TRACE THVM_TRACE [--show N]
[--json OUT]` reads both traces with the activations, keeps the generating
inferences (resolution, superposition, factoring, equality resolution and
factoring, unit-resulting resolution), groups the conclusions under the
activation that made them, and reports the activation prefix, how many
activations and conclusions agree in order before the first difference,
that difference with the conclusions around it, and the two sides as sets.

## Vampire's preprocessing: `THVM_FOL_VPP`

`--fol-vpp=1` (`THVM_FOL_VPP=1`) runs Vampire's preprocessing of a clause
set (`tools/atp_cli/vampire_pp.c`) before the clausal engine starts, in
the order of `Shell/Preprocess.cpp`. Each step is a port of the Vampire
file named below and has the knob of the strategy option it mirrors;
`--fol-vpp=1` turns on the three that Vampire runs by default (`updr`,
`fde=all`, `erd`), the others stay off as in Vampire:

| Step | Vampire option | Knob | Vampire source |
| --- | --- | --- | --- |
| SInE selection | `ss`, `sd`, `st`, `sgt` | `--fol-ss`, `--fol-sd`, `--fol-st`, `--fol-sgt` | `Shell/SineUtils.cpp` |
| unused predicate definition removal (definition halves on the formulas, `fof_pd_records`; pure predicates on the clauses) | `updr` | `--fol-updr` | `Shell/PredicateDefinition.cpp` |
| function definition elimination | `fde=all`, `fde=unused` | `--fol-fde=1`, `--fol-fde=2` | `Shell/FunctionDefinition.cpp` |
| inequality splitting | `ins=N` | `--fol-ins=N` | `Shell/InequalitySplitting.cpp` |
| equality resolution with deletion | `erd` | `--fol-erd` | `Shell/EqResWithDeletion.cpp` |
| Twee goal transformation | `tgt=ground`, `tgt=full` | `--fol-vtgt=1`, `--fol-vtgt=2` | `Shell/TweeGoalTransformation.cpp` |
| equality proxy | `ep=R`, `ep=RS`, `ep=RST` | `--fol-ep=1`, `--fol-ep=2`, `--fol-ep=3` | `Shell/EqualityProxy.cpp` |

A Vampire strategy string maps over directly: `ins=1` is `--fol-ins=1`,
`fde=unused:erd=off` is `--fol-fde=2 --fol-erd=0`, `sd=1:ss=axioms` is
`--fol-ss=1 --fol-sd=1`. The steps read the engine's clause roles, so
`hypothesis` clauses are Vampire's assumptions (not goals, which the Twee
goal transformation rewrites) only under `--fol-hyp-goal=0`. SInE's
candidates are the clauses of Vampire's
axiom roles (`axiom`, `plain`, `definition`; `Parse/TPTP.cpp`), or the included ones under `--fol-ss=2`. When SInE
leaves clauses out, a saturation no longer shows the problem
satisfiable. The engine's own SInE cone past 512 clauses is off under
these knobs.

The steps keep Vampire's unit list and clause numbers: the input clauses
are numbered in file order, and each clause a step creates takes the next
number. Vampire orders the two sides of an equality by the order its
parser built the terms, and inequality splitting and definition discovery
read that order, so the module numbers the input's terms and symbols the
way the parser does (`Parse/TPTP.cpp`, `Indexing/TermSharing.cpp`). It
then models the clauses' entry into saturation
(`Saturation/SaturationAlgorithm.cpp`, `init`, `addInputClause`,
`newClausesToUnprocessed`, `createISE`):

- Duplicate literal removal and trivial inequality removal rewrite a
  clause into a new numbered one, under `sos=on` the axioms first in list
  order, then the other clauses in reverse list order (the order they pop
  off Vampire's `_newClauses` stack).
- The engine receives the clauses in clause number order, the order
  Vampire's passive container breaks ties in, except that under `sos=on`
  the axioms come first, in list order, the order Vampire activates them.

Clauses a step rewrote or introduced are cited in a `--proof` as clauses
of the problem file, which a proof checker rejects: the module serves
trace parity, and the portfolio's defaults leave it off.

## Vampire's passive container: `THVM_FOL_VQ`

`--fol-vq=2` (`THVM_FOL_VQ=2`) replaces the engine's age/weight queue with
Vampire's `AWPassiveClauseContainer`
(`Saturation/AWPassiveClauseContainers.cpp`); `--fol-vq=1` adds Vampire's
literal ordering (below). A clausal lane whose configuration sets `.vorder`
runs mode 2 with `THVM_FOL_VGEN=1` unless the variables are set
(`fof_lane_vampire_order`); the in-process portfolio sets it for the lanes
of `TPTP_VORDER_LANES` (`wl/THVMLink/CSource/thvmlink_tptp.c`). A lane's
`.vq` asks for mode 1. The container:

- The age/weight choice is Vampire's balance: a weight pick subtracts the
  age ratio, an age pick adds the weight ratio, and the first pick is by
  weight.
- The weight is Vampire's (`Kernel/Clause.cpp`): the symbol count without
  the engine's `+1` per literal. `nwc` multiplies non-goal clauses only
  (`Clause::computeWeightForClauseSelection`), and it is 10 unless set, as
  Vampire's default is.
- Ties: the weight queue orders by (weight, age, input type, number), the
  age queue by (age, weight, input type, number); a negated conjecture's
  descendants come before an assumption's, before an axiom's.
- Ages: a generating inference gets the oldest parent's age plus one; a
  simplification's conclusion keeps the age of the clause it simplified
  (`Kernel/Inference.cpp`, `SimplifyingInference1` and `2`): the
  rewritten clause's under demodulation, under subsumption resolution
  the age of the clause that loses the literal, under trivial inequality
  removal, destructive equality resolution and condensation the
  simplified clause's, through a chain of them the generating
  conclusion's.

## Vampire's literal ordering

Under `--fol-vq=1` the engine also orders literals as Vampire does
(`PrecedenceOrdering::compare`, `Kernel/Ordering.cpp`), which decides the
maximal literals and so what the complete selections select:

- Of complementary literals the negative one is the smaller.
- Predicate levels come first: equality lowest, an interpreted
  (arithmetic) predicate next, every other predicate above. Vampire's
  literal comparison mode `lcm` is `--fol-lcm` (`THVM_FOL_LCM`): under
  `0` (standard, the default) all other predicates share one level,
  under `1` (predicate) and `2` (reverse) the levels follow the
  predicate precedence.
- Two equalities compare by `compareEqualities`
  (`Kernel/Ordering_Equality.cpp`), blind to their signs.
- Two predicate literals compare by `comparePredicates`: under LPO by the
  predicate precedence alone, and argument by argument on one predicate
  (`Kernel/LPO.cpp`); under KBO by the weight of the arguments, the
  predicate symbol weighing nothing, then the predicate precedence, then
  the variable condition (`Kernel/KBO.cpp`). Under `lcm=reverse` a
  negative literal is below a positive one of the same predicate and the
  order is reversed among negative ones.

The precedence is the engine's (`--fol-sp`, `--fol-spb`), which numbers
predicates and functions in one order; only the order within each kind
matters, and it is Vampire's when the scheme is: `--fol-sp=1` is
Vampire's default `frequency` (rare symbols greater, ties by first
occurrence), so a strategy without `sp` runs with `--fol-sp=1`.
`THVM_FOL_TRACE_GIVEN` prints the precedence first, smallest symbol
first, predicates and functions apart, as `name/arity:weight`: compare
it with Vampire's `--show_ordering on`.

`--fol-hyp-goal=0` (`THVM_FOL_HYP_GOAL=0`) reads TPTP `hypothesis` clauses
as Vampire does, as assumptions: they stay in the set of support but their
descendants are no goal clauses (`Kernel/Inference.hpp`, `isGoal`).

`--fol-select` 11 to 14 are Vampire's incomplete `BestLiteralSelector`
numbers 1002, 1003, 1004 and 1010 with their exact comparator chains
(`Kernel/LiteralSelector.cpp`, `Kernel/LiteralComparators.hpp`), down to
Vampire's `LexComparator`; 15 and 16 are its `SpassLiteralSelector` numbers
21 and 22 (`Kernel/SpassLiteralSelector.cpp`): the heaviest negative
literal, under 21 only when several literals are maximal.

17 to 22 are Vampire's `ELiteralSelector` numbers 30 to 35
(`Kernel/ELiteralSelector.cpp`), each falling back to the maximal
literals: 30 every negative literal, 31 a negative equality between two
variables, 32 the lightest negative literal, 33 the negative literal with
the largest `100 * diff + weight` (`diff` the weight difference of an
equation's sides, else the weight less one), 34 the same among ground
negative literals, 35 a ground one first. Each scans the literals last
to first and keeps the first best, so ties go to the later literal.

23 and 24 are Vampire's `LookaheadLiteralSelector` numbers 11 and 1011
(`Kernel/LookaheadLiteralSelector.cpp`): as the clause activates, the
literal with the fewest generating inferences against the active set
(binary resolutions with eligible literals, superpositions from it into
their rewritable subterms and into it from their equations, its own
equality resolution), ties to the greatest by the 1003 comparator chain;
11 chooses among the negative literals and a lone positive maximal one,
and selects the maximal literals in a clause without negative literals,
1011 among all literals. A Vampire strategy with a negative number
(`dis-1011`, `lrs-34`) adds `--fol-rev-pol=1`.

Under `sos=on` Vampire moves each input axiom straight into active, in
the order of its preprocessed clause list
(`Saturation/SaturationAlgorithm.cpp`, `addInputSOSClause`), and the
engine's `--fol-sos=2` loads them in input order: the two orders agree
except where preprocessing moves a clause. `fde=unused` does
(`Shell/FunctionDefinition.cpp`, `removeUnusedDefinitions`): it takes
the first unit definition of each function out of the list, drops the
ones whose function occurs nowhere else and puts the rest back at the
front. Vampire's preprocessing (`--fol-fde=2`, below) does the same
before the engine loads the clauses; with it the engine loads
SWV294-1's 708 axioms that Vampire keeps in Vampire's order.

## Vampire's AVATAR: `THVM_FOL_VAVATAR`

`--fol-vavatar=1` (`THVM_FOL_VAVATAR=1`, with AVATAR on) makes the engine
split, name and choose branches as Vampire does with its defaults
`aac=ground`, `anc=known`, `amm=on`, `sas=minisat`. Other values are
Vampire's options, `key=value` separated by `:`: `aac=none`,
`anc=none|known|all_dependent|all`, `amm=off`.

- Names (`Saturation/Splitter.cpp`, `tryGetComponentNameOrAddNew` and
  `getComponents`): a split clause's components are named in descending
  order of their first literal, so the last literal's component first. A
  ground unit takes its atom's SAT variable, negated when the literal is
  negative; with `aac=ground` its complement is a component too, named by
  the opposite literal and stored before it. Any other component gets a
  fresh variable. A name outlives its clauses: a component derived again
  later gets the same name.
- SAT clauses (`doSplitting`, `handleNonSplittable`, `handleEmptyClause`):
  the split clause is the negated dependencies and the names, added again
  each time the clause is derived; a branch refutation is the negated
  dependencies; a non-splittable clause that is a known component (or,
  under `anc=all`, any clause) adds the negated dependencies and its name
  once. `SATClause::removeDuplicateLiterals` sorts, dedupes and drops
  tautologies before the solver sees them.
- The solver (`src/vsat/`) is the MiniSat Vampire bundles
  (`Minisat/core/Solver.cc`, `mtl/Heap.h`, `mtl/Sort.h`) with Vampire's
  settings, under `SAT/MinimizingSolver.cpp`, stacked as
  `SplittingBranchSelector::init` stacks them. Fresh variables have
  activity 0, decide false, and leave MiniSat's heap in the order 1, n,
  n-1, ...; phase saving, Luby restarts, learnt clause cleanup and the
  float clause activities follow the original. The minimizer keeps true
  only the variables some clause needs, choosing by the count of clauses
  each would satisfy.
- Model updates (`Splitter::onAllProcessed`, `updateSelection`): after a
  given clause's conclusions are processed, if any SAT clause was added,
  the model is recomputed; for each variable in order a true one selects
  its positive name and drops its negative one, a false one the reverse,
  a don't-care drops both. Components leave first, then the new ones
  enter. The engine's guard theory (`src/cdcl/`) still records every
  clause for proofs and confirms an unsatisfiable SAT theory.

Under `THVM_FOL_TRACE_GIVEN` the engine also prints these events as
`[TG] split: deps -> names`, `[TG] proved: deps`,
`[TG] non-splittable: deps -> name` and `[TG] recomputeModel: +: ...`
and `-: ...`, in Vampire's names. Vampire prints its own with
`--show_splitting on`:

```
vampire --decode '<strategy>' --show_new on --show_active on --show_splitting on --proof_extra free -p off PROBLEM.p
```

`tools/vampire_align/avatar_replay.py VAMPIRE_TRACE [aac=..] [anc=..] [amm=off]`
rebuilds Vampire's SAT clause stream from such a trace, with the model
Vampire chose after each step; `bin/test_vsat STREAM...` feeds a stream to
the solver and checks every model (`tests/atp/test_vsat.c` embeds two).
With `--compare VAMPIRE_TRACE THVM_TRACE` the tool lines Vampire's events
up against the engine's and reports the matching prefix.

The solver reproduces every model of the eight pilots' streams: LAT030-1
(6), SYO678-1 (47, `aac=none`), LAT083-1 (22) and LAT080-1 (23,
`anc=all`), SET265-6 (34, `aac=none:amm=off`), SWC192-1 (13, `sac=on`),
LCL024-1 (95, `sac=on`) and GRP312-1 (92). In the engine the AVATAR
events follow Vampire's for as long as the clause streams agree:

| Problem | Activations before | Activations after | AVATAR events after (models) |
| --- | --- | --- | --- |
| LAT030-1 | 0 | 11 | 6 of 14 (3 of 6) |
| SYO678-1 | 39 | 39 | 2 of 409 (1 of 47) |
| LAT083-1 | 13 | 13 | 18 of 46 (9 of 22) |
| LAT080-1 | 13 | 13 | 18 of 48 (9 of 23) |
| SET265-6 | 5 | 5 | 0 of 108 |
| SWC192-1 | 0 | 0 | 2 of 27 (1 of 13) |
| LCL024-1 | 0 | 0 | 0 of 257 |
| GRP312-1 | 0 | 0 | 0 of 562 |

Activations are the aligner's matching prefix without and with the knob
under each problem's closest configuration. An event compares only SAT
literals: on SYO678-1 the engine's name 2 stands for another literal of
the first split clause, because the engine's resolvent lists its literals
in another order than Vampire's, and the activations part at 40.

## Vampire's generation order: `THVM_FOL_VGEN`

`--fol-vgen=1` (`THVM_FOL_VGEN=1`) runs the given clause's generating
inferences as Vampire 5.0.1 does (`src/fol/vgen.c`):

- Calculus. Vampire's generating inferences are its superposition
  calculus, so the given clauses generate in Vampire's order only under
  `cnf_set_sup` with an ordering, or when no input clause has an
  equation; otherwise they generate as without the mode, since
  Vampire's rules would skip every paramodulation and a saturation would
  claim a model (`cnf_vgen_entry`, `tests/atp/data/saturation/self_overlap.p`).

- Entry. Vampire forward-simplifies its input clauses off a stack, the
  last one first (`SaturationAlgorithm::init`, `newClausesToUnprocessed`),
  so before the first given an input goes when an input after it subsumes
  it, and of two variants the earlier one goes; under Otter a retained
  input also subsumes stored ones backward when backward subsumption is on
  (`Otter::onClauseRetained`). Under Discount and `sos` nothing goes
  (`cnf_vgen_entry`).

- Numbers. A clause gets Vampire's number when it is built
  (`Kernel/Clause.cpp`), and the passive queues break their last tie by
  it, so equal keys activate in Vampire's order. Vampire simplifies a
  given's conclusions only after building them all, last first
  (`SaturationAlgorithm::newClausesToUnprocessed`), so a conclusion that
  forward simplification replaces is numbered after every conclusion of
  its activation, in reverse order; the engine keeps the key
  (activation, replaced, index) that orders clauses the same way.
- Literal order. Activation reorders the given's literals as Vampire's
  selector leaves them, selected first; the given then enters the indices
  before its inferences run (`Saturation/SaturationAlgorithm.cpp`,
  `activate`), and a clause deleted meanwhile leaves them after.
- Partners. Binary resolution, the superposition subterm index and its
  left-side index are Vampire's substitution trees (`src/fol/vtree.c`,
  `Indexing/SubstitutionTree*`), so partners come back in Vampire's order.
  Keys and conclusions take any number of arguments; a key deeper than
  the trees take, and a conclusion deeper than the substitution walker
  follows, leave inferences out, and each one counts in `g_fol_lost`, so
  the run claims no saturation.
- Rules and conclusions. The rules run in `CompositeGIE`'s order (binary
  resolution, factoring, forward then backward superposition, equality
  resolution, equality factoring); positions follow
  `EqHelper::getSubtermIterator` and `getSuperpositionLHSIterator`, the
  literals of a conclusion are laid out as each rule builds them, the
  variables numbered in order of first application (`RobSubstitution`),
  and an equation's sides are ordered as `TermSharing::argNormGt` orders
  them. Subsumption then matches an equation either way round, as
  Vampire's `MLMatcher` does.
- Selection. Vampire's Discount loop simplifies a selected clause before
  activating it (`Saturation/Discount.cpp`, `forwardSimplify`): forward
  subsumption and subsumption resolution first, then one demodulation
  step. A clause replaced there goes back to passive through the
  unprocessed clauses, and that selection activates nothing; the engine
  otherwise activates the replacement at once. A new conclusion, too,
  meets subsumption before demodulation, so one an active clause subsumes
  is deleted unrewritten. Every simplifying inference, not demodulation
  alone, keeps its main premise's age (`Kernel/Inference.cpp`).

`--fol-prc=1` (`THVM_FOL_PRC=1`) adds Vampire's partial redundancy check
`prc=on` (`Shell/PartialRedundancyHandler.cpp`): when a positive unit
resolves a literal away, or a unit equation rewrites a clause into a
smaller one, that instance of the clause is recorded, and later
resolutions and superpositions on an instance of it are skipped.

Five Vampire defaults the strategy strings leave implicit also shape the
trace. Vampire 5's symbol precedence is by frequency, rare symbols greatest
(`sp=frequency`, `--fol-sp=1`). It runs no backward demodulation unless
`bd` is set (`--fol-bd=2`), and no backward subsumption unless `bs` is
(`--fol-bs=0`). Its demodulation of a positive unit at the top of a side
is checked by encompassment (`drc=encompass`, `--fol-drc=1`): a clause of
more than one literal is always redundant, a unit when the redex is a
proper instance of the rule. `doe=on` (`--fol-doe=1`) demodulates
equational literals only.

On BOO017-1 under its CASC strategy
(`dis+1003_16_to=lpo:...:prc=on:doe=on:av=off`), the engine with these
knobs activates Vampire's 372 clauses in Vampire's order and builds
Vampire's 1,646 conclusions in Vampire's order; the traces part only
after the empty clause, where Vampire still builds the rest of the last
given's conclusions. Across the 77 BOO problems run under the same
strategy (`--fol-sp=1 --fol-bd=2 --fol-bs=0` and the four knobs), 19
match Vampire's activations to the end (BOO003-1, BOO004-1, BOO006-1,
BOO009-1, BOO011-1, BOO013-1 among them), and the matched activation
prefixes add up to 14,513, from 779 under the earlier mapping of the
strategy (`--fol-sp=3`, none of these knobs).

## What still separates the traces

The first divergence of each traced problem, and the Vampire mechanism
behind it, is the list of what trace-level parity still needs:

- AVATAR, past what `THVM_FOL_VAVATAR` ports: names follow the engine's
  literal order, which differs from Vampire's in generated clauses
  (SYO678-1); clauses split or registered at activation (`sac=on`,
  `anc=all`) come in another order once the passive queues differ
  (LAT083-1, an extra registration before Vampire's tenth); and Vampire
  never activates a refuted branch's complement component (LAT030-1, `b =
  join(...) <- (1)`, most likely rewritten to a tautology when selected),
  while the engine activates a partly rewritten copy and spends its search
  under it.
- The order the input clauses meet AVATAR when it splits at insertion
  (`sac` off). Vampire splits them as they leave its unprocessed queue,
  which they enter in reverse list order; the engine splits them as they
  are inserted, in clause number order. Passing Vampire's clause numbers
  to the engine as its tie-break would let it insert in Vampire's order.
- Under `THVM_FOL_VGEN`, what the engine still approximates:
  - Term ages. `TermSharing::argNormGt` orders two non-variable sides by
    the age of their shared terms; the engine keeps a registry of the
    terms it has built, in its own order, so a disequality between two
    fresh terms can come out reversed (BOO020-1).
  - Replacement chains. A conclusion simplified in several steps takes
    one number per step in Vampire, interleaved round by round with the
    other conclusions' steps; the engine numbers it once, in the first
    round.
  - Variable numbers under `prc=on`. Vampire applies the unifier to a
    recorded clause's variables in hash-map order before building a
    superposition, which shifts the conclusion's variable numbers; the
    engine applies them in variable order.
  - Leaf order. A sorted leaf of Vampire's term indices orders the
    entries of one clause by literal id, then by the term's address; the
    engine orders them by literal position, then by term age, so two
    partners in one clause can come back swapped (BOO019-1, BOO068-1).
  - Forward simplification rounds. Vampire tries subsumption resolution
    before demodulation and demodulates one step per round, deleting a
    clause subsumed after any step; the engine runs subsumption first,
    then demodulates to normal form, then subsumption resolution.
  - The last activation. After the empty clause Vampire still builds the
    rest of the given's conclusions; the engine stops.
