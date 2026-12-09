# Aligning the clausal engine with Vampire's given-clause stream

How to compare the clausal engine (`src/fol/sat.c`) with Vampire 5.0.1
activation by activation, and the knobs that bring its passive container
and literal selection to Vampire's.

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

## Vampire's passive container: `THVM_FOL_VQ`

`--fol-vq=1` (`THVM_FOL_VQ=1`) replaces the engine's age/weight queue with
Vampire's `AWPassiveClauseContainer`
(`Saturation/AWPassiveClauseContainers.cpp`):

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
  demodulated clause keeps its own (`Kernel/Inference.cpp`).

`--fol-hyp-goal=0` (`THVM_FOL_HYP_GOAL=0`) reads TPTP `hypothesis` clauses
as Vampire does, as assumptions: they stay in the set of support but their
descendants are no goal clauses (`Kernel/Inference.hpp`, `isGoal`).

`--fol-select` 11 to 14 are Vampire's incomplete `BestLiteralSelector`
numbers 1002, 1003, 1004 and 1010 with their exact comparator chains
(`Kernel/LiteralSelector.cpp`, `Kernel/LiteralComparators.hpp`), down to
Vampire's `LexComparator`; 15 and 16 are its `SpassLiteralSelector` numbers
21 and 22 (`Kernel/SpassLiteralSelector.cpp`): the heaviest negative
literal, under 21 only when several literals are maximal.

## Vampire's generation order: `THVM_FOL_VGEN`

`--fol-vgen=1` (`THVM_FOL_VGEN=1`) runs the given clause's generating
inferences as Vampire 5.0.1 does (`src/fol/vgen.c`):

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

- AVATAR's model. Vampire names the components of a split clause with
  SAT variables, the last literal's component first, names a ground
  negative component by its atom's variable negated, and asks minisat for
  a model, which a minimizer then trims (`Saturation/Splitter.cpp`,
  `SAT/MinimizingSolver.cpp`). Minisat decides fresh variables false in
  the order its activity heap returns them; on LAT030-1 that makes the
  last literal's component (named `~1`) the branch, on SYO678-1 the third
  of four positive components (`+2`, the heap returning 1, 4, 3). The
  engine takes the earliest literal's component instead.
- Preprocessing the engine lacks: inequality splitting
  (`Shell/InequalitySplitting.cpp`), equality resolution with deletion on
  the input (`Shell/EqResWithDeletion.cpp`), the definitions and folding
  of `tgt=ground` on a non-equational goal, unused predicate definition
  removal, and SInE with a depth limit on small inputs (`sd=1`), which
  the engine runs only past 512 clauses.
- Literal ordering: Vampire compares literals of different predicates by
  a predicate precedence, so fewer literals are maximal than in the
  engine, which changes what Spass selection 21 selects.
- The set-of-support preload order (`sos=on`).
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
