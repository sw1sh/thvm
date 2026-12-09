# Aligning the clausal engine with Vampire's given-clause stream

How to compare the clausal engine (`src/fol/sat.c`) with Vampire 5.0.1
activation by activation, and the knobs that bring its passive container,
literal selection and AVATAR to Vampire's.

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
- Preprocessing the engine lacks: inequality splitting
  (`Shell/InequalitySplitting.cpp`), equality resolution with deletion on
  the input (`Shell/EqResWithDeletion.cpp`), the definitions and folding
  of `tgt=ground` on a non-equational goal, unused predicate definition
  removal, and SInE with a depth limit on small inputs (`sd=1`), which
  the engine runs only past 512 clauses.
- Literal ordering: Vampire compares literals of different predicates by
  a predicate precedence, so fewer literals are maximal than in the
  engine, which changes what Spass selection 21 selects.
- The set-of-support preload order (`sos=on`) and Vampire's clause
  numbers: among clauses of equal key Vampire activates the lower number,
  and it numbers a given clause's conclusions in the order its
  substitution trees return the partners, not in the order the partners
  were activated.
