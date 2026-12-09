# Aligning the clausal engine with Vampire's given-clause stream

How to compare the clausal engine (`src/fol/sat.c`) with Vampire 5.0.1
activation by activation, and the knobs that bring its input clauses,
passive container and literal selection to Vampire's.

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
| unused predicate definition removal (pure predicates) | `updr` | `--fol-updr` | `Shell/PredicateDefinition.cpp` |
| function definition elimination | `fde=all`, `fde=unused` | `--fol-fde=1`, `--fol-fde=2` | `Shell/FunctionDefinition.cpp` |
| inequality splitting | `ins=N` | `--fol-ins=N` | `Shell/InequalitySplitting.cpp` |
| equality resolution with deletion | `erd` | `--fol-erd` | `Shell/EqResWithDeletion.cpp` |
| Twee goal transformation | `tgt=ground`, `tgt=full` | `--fol-vtgt=1`, `--fol-vtgt=2` | `Shell/TweeGoalTransformation.cpp` |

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
- The order the input clauses meet AVATAR when it splits at insertion
  (`sac` off). Vampire splits them as they leave its unprocessed queue,
  which they enter in reverse list order; the engine splits them as they
  are inserted, in clause number order. Passing Vampire's clause numbers
  to the engine as its tie-break would let it insert in Vampire's order.
- Vampire's clause numbers: among clauses of equal key Vampire activates
  the lower number,
  and it numbers a given clause's conclusions in the order its
  substitution trees return the partners, not in the order the partners
  were activated.
