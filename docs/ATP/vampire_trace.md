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

The reader records which labels preprocessing introduced in this
signature. Retries can reuse these symbols. Reloading the input clears
the marks, so a user function named `sF0` or predicate named `sP0`
remains protected even when it receives a previously generated label.
The reader records the probe slot of each new name in insertion order.
Rolling back a strategy clears only the appended slots and their marks.
Since an earlier lookup never probed past a slot inserted later, the
prefix still has exactly the same lookup paths after rollback.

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
| general splitting | `gsp` | `--fol-gsp` | `Shell/GeneralSplitting.cpp` |
| Twee goal transformation | `tgt=ground`, `tgt=full` | `--fol-vtgt=1`, `--fol-vtgt=2` | `Shell/TweeGoalTransformation.cpp` |
| equality proxy | `ep=R`, `ep=RS`, `ep=RST`, `ep=RSTC` | `--fol-ep=1` to `4` or `cfg:ep=1` to `4` for clausal refutation, `RSTC` on untyped input only | `Shell/EqualityProxyMono.cpp` |
| blocked clause elimination | `bce=on` | `cfg:bce=1`, `THVM_FOL_BCE` | `Shell/BlockedClauseElimination.cpp` |

Blocked clause elimination comes last. A clause goes when one of its
literals, not an equation nor an interpreted atom, resolves with every other
clause to a tautology only; with equations in the input the arguments of the
two literals are compared modulo the equations the resolvent would hold
instead of being unified. A saturation without the dropped clauses still
answers Satisfiable, since a model of the rest extends to them. Where these
steps do not run, the engine's own pass (`cnf_bce_inputs`) does the same on
fewer clauses. One order differs: with an equality proxy Vampire replaces the
equations before this step and thvm after it.

For a fresh, uninterpreted equality-proxy lane, the checked input
contains only predicates after replacement. As in Vampire's
`Saturation/SaturationAlgorithm.hpp:60-64` and
`Saturation/SaturationAlgorithm.cpp:1462-1474`, the lane omits
superposition and equality-specific generation. It builds no subterm
index for superposition or backward demodulation. With binary resolution
disabled it also skips the Vampire resolution tree. Unit-resulting
resolution and subsumption still receive every required clause. A native
equality reaching this clause store aborts the lane, since earlier
clauses have no equality index entries. Arithmetic lanes retain the
ordinary indexes.

Under `vorder=2` the numbers that break ties follow
`Shell/EqualityProxy.cpp`: the clauses whose equations were replaced come
after the other inputs, the axioms of the proxy last. These axioms count as
axioms of the problem file, and with formula ages (`s2a_formula=1`) they
are as far from the goal as a formula can be, age 255.

All clausal lanes use `src/fol/resolve_unit.c` for unit-resulting
resolution, including reversed equalities and lifted units. The resolver
checks the deadline between pivots. It renames the unit apart, unifies its pivot
using separate banks of 256 variables for each premise, then substitutes
and numbers the remaining variables in one walk over the result literals.
An input outside the bank aborts the lane. A result that exceeds 256
variables is dropped and marks the search incomplete. As in
`Kernel/RobSubstitution.hpp:218-251`, the result of a dereferenced
compound term can be reused. A cache entry checks the full term handle.
A collision simply repeats the walk. The cache is reset between renaming
and applying the substitution, and dies before the next inference or
collection. A failed unification releases the temporary renamed nodes.
The ordinary binary derivation records are unchanged. In a predicate-only
proxy lane, intermediate clauses used only for replay can skip subsumption
indexing.

For a [shared term](shared_terms.md), the clause signature saves
the symbol count under the pair of term handle and depth. Every
occurrence adds that weight. A second visit adds no new bits or
variable numbers. The depth matters because the symbol count stops at
256 levels and the function mask becomes conservative there. A separate
iterative scan then checks the variable range beneath the cutoff. Both
walks poll the deadline so that a partial signature is never queued.
Admission reuses the signature computed for forward subsumption while
the clause is unchanged. Split components and rewritten conclusions
get new signatures. The store rejects a variable outside the first
bank before any unit can be renamed into that range.
`tests/atp/test_fol.c` checks the mask, weight, variable range and
deadline. `tests/atp/test_fol_urr_equality.c` compares the resolvent
with ordinary resolution and exercises the high variable numbers.

Substitution must finish before either input pass removes a disequality.
If scratch allocation fails, the pass keeps that clause. Full Twee goal
transformation skips a key it cannot normalize. Function unfolding takes
definitions of at most 64 arguments and uses them only at the declared
arity. If it cannot check the dependencies or complete a substitution
after detaching the definitions, it abandons the lane.

For the optional clausal preprocessing pass, `ins=1` is `--fol-ins=1`,
`fde=unused:erd=off` is `--fol-fde=2 --fol-erd=0`, `sd=1:ss=axioms` is
`--fol-ss=1 --fol-sd=1`. The in-process decoder also sets `erd_off=1`
for `erd=off` to skip the earlier pass in the input loader. `vstrat.py spec`
maps `tgt=ground` and `tgt=full` to `vpp.tgt=1` and `vpp.tgt=2`.
Full mode can name nonground goal terms when their definitions reduce
constant-weight Knuth-Bendix term weight.
The transformation indexes normalized subterms by structural hash. A
fold finds its dependencies by the fresh symbols in the term and cites
them in definition order.
The decoder maps `gsp=on` to `vpp.gsp=1`. General splitting takes a
least-connected variable and moves its literals to a component clause. A
fresh predicate over its neighbors links the component to the remaining
clause. Ties and the order of the predicate's arguments follow Vampire's hash
tables (`Lib/Set.hpp`, `Lib/DHMultiset.hpp`), which `vampire_pp.c` fills with
the same variables in the same order. The proof records the defining
formula for that predicate and cites it in the split clauses.
The steps read the engine's clause roles, so
`hypothesis` clauses are Vampire's assumptions (not goals, which the Twee
goal transformation rewrites) only under `--fol-hyp-goal=0`. SInE's
candidates are the units of Vampire's axiom roles (`axiom`, `plain`,
`definition`; `Parse/TPTP.cpp`), or the included ones under
`--fol-ss=2`. When SInE leaves clauses out, a saturation no longer shows the problem
satisfiable. The engine's own SInE cone past 512 clauses is off under
these knobs.

SInE chooses among the input formulas, as `Shell/Preprocess.cpp` runs it
before clausification (`fof_vpp_formula_sine` in
`tools/atp_cli/fof_split.c`). A formula is one unit, made of its atoms,
however many clauses it has, and no Skolem symbol exists yet. Counted on
the clauses, a Skolem symbol would be the least frequent symbol of its
clauses, so nothing could reach them. The clauses of the chosen formulas
follow in the order SInE took the formulas. A formula's clauses take their
numbers in that order, after all the input numbers, and a `cnf` input
keeps its own. The clauses are counted instead only when no map from
clauses to formulas is at hand or a formula is nested past 512 levels.
`tests/atp/atp_inproc_formula_sine.sh` checks these cases.

The SInE index counts each symbol once per unit. Each symbol has a
list of its units in reverse input order. `$true` and `$false` are no
symbols, and the equalities of all sorts are one. For each unit the index
also stores the count of its least frequent symbol. A breadth-first
walk from the seeds visits each reached symbol once. At that point it
tests the generality threshold and tolerance against the stored counts
(`Shell/SineUtils.cpp:290-501`). The order of selection is the queue for
the next depth. Units without symbols follow in input order. A failed
allocation leaves the input clause list unchanged.

When several unit-equation strategies select premises from the same
loaded clauses, they share this index and the parser's numbering of
terms and symbols. Each selection copies only the clauses it reaches.
It takes a private copy of the numbering tables so that unfolding and
fresh definitions cannot change the next selection. A collection
invalidates the term handles in the cache. An earlier premise filter
changes symbol counts and therefore bypasses the cache. On an input
consisting entirely of universal unit equations, no strategy can reload
the original clauses with a different clausification. The large-input
portfolio can therefore keep the index across strategies that do not
select premises. A split-queue search following entry 18 uses its own
search state and the same index.
`tests/atp/test_vampire_pp.c` compares repeated selections with fresh
runs using the same seeds and checks isolation of term numbers.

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
  They keep their clause numbers (`cnf_set_input_number`), by which a large
  leaf of an index lists them (`tests/atp/atp_inproc_sos_order.sh`).

A lane whose configuration sets one of these steps (`FofPpCfg.vpp`, the
`vpp.*` fields of a `THVM_TPTP_LANE=cfg:...` lane) runs the whole
pipeline. Its own definition unfolding (`unfold_defs`, Vampire's default
`fde=all`) then runs as the module's `fde=all`, in Vampire's place before
inequality splitting and the Twee goal transformation, so the engine does
not unfold the Twee definitions again.

In a `--proof`, each clause a step rewrote or introduced is a derived
step: an `inference(<rule>, [status(thm)], [...])` over the input clause
it came from (its conversion lineage, `c<k>`) and every definition its
steps used. The rules are `function_definition_unfolding` (the
definitions' clauses), `inequality_splitting` and
`inequality_splitting_name_introduction` (the leaf
`![X0] : (sP(X0) <=> X0 != t)`), `equality_resolution_with_deletion`,
`definition_folding` and `function_definition` (the leaves
`t = sF(X..)`, after the definitions of the `sF` symbols `t` holds),
`duplicate_literal_removal` and `trivial_inequality_removal`. Each
introduced symbol is a leaf `introduced(definition,
[new_symbols(definition, [s])])` that `CheckProof` confirms as a
definition, and each step is entailed by its premises.

The strategy decoder maps an explicit `ins=N` to `vpp.ins=N` in the
lane spec or initializer. A positive threshold enables inequality
splitting, and zero keeps it off. A transformed proof cites the
original clause and the fresh predicate's definition.

### Goal guessing

`--fol-gtg` and `--fol-gtgl` set Vampire's `guess_the_goal` and
`guess_the_goal_limit` on a clausal lane. The in-process lane accepts
the same settings as `cfg:...,gtg=3,gtgl=3`, and `vstrat.py` maps
both settings from an explicit Vampire strategy.

The symbol test counts each function symbol once per parsed formula.
Vampire guesses before it writes `$difference` with `$sum` and `$uminus`, so
the scan takes such a term for the difference it was (`fof_gtg_term`).
A guessed formula contributes goal clauses to the set of support,
non-goal weight, goal-symbol precedence and the Twee goal transformation.
In axiom-based SInE, guessed formulas become seeds and TPTP assumptions
(`hypothesis`, `theorem`, and `lemma`) become candidates. The original
roles and clausification lineage remain available for proof replay.

## Equational tautology removal

The clausal lane option `etr=1` implements Vampire's `etr=on`
(`Inferences/EquationalTautologyRemoval.cpp:27-92`). It extends the
syntactic tautology check on lane inputs, generated clauses and simplified
clauses. Direct C callers of `cnf_add_clause` and `cnf_add_clause_goal`
must filter inputs themselves before insertion.
For example, `X != Y | ~p(f(X)) | p(f(Y))` follows from
congruence for every assignment to its variables.

A clause needs a negative equality and either a positive equality or
opposite signs of the same predicate. Negate the equalities and the
matching predicate literals in a fresh congruence closure. Each variable
has its own rigid identity. A conflict justifies deleting the clause
without using any active unit or AVATAR assumption. No proof step is
needed for a deleted tautology. This check skips native typed equality,
unsupported terms and failed conversions, including traversals above
65,536 visits across conversion and propagation. Compare `[TP] final` input numbers with the ordinary
lane under `THVM_FOL_TRACE_GIVEN=1`.

## A lane that follows Vampire's search

`tools/casc/vstrat.py spec STRATEGY` maps a strategy's options onto a
lane. `vstrat.py follow STRATEGY` adds the keys under which the lane also
takes Vampire's order of search, each described in its section below:

| Key | What it switches on |
| --- | --- |
| `vorder=2` | Vampire's passive container and its generation order (level 1), and its order of the input, see [below](#the-order-of-the-input-vorder2) |
| `vavatar=1` | with AVATAR on, Vampire's AVATAR in place of the engine's |
| `vav_queue=1`, `vav_fsr=1`, `add=2` | with AVATAR on, Vampire's unprocessed queue after a change of model, see [below](#the-queue-after-a-change-of-model-vav_queue) |
| `vq=1`, `lma=1` | Vampire's literal ordering, and its maximality aftercheck unless `lma=off`. The first limits what a saturation may claim ([saturation.md](saturation.md)) |
| `hyp_assume=1` | a TPTP `hypothesis` read as an assumption, no goal clause |
| `split_entry=1` | input clauses are simplified, and with AVATAR on and `sac` off split, as they enter the search |
| `vpp.fde`, `vpp.updr`, `vpp.erd` | definition elimination, unused predicate removal and equality resolution with deletion in the preprocessing port, at Vampire's place. `der=0`, as Vampire has no such rule during the search |
| `otter_fd=2`, `otter_fsr=1` | on Otter and limited resource lanes, simplification by the passive clauses and of the input clauses |
| `vpp.ss`, `vpp.st`, `vpp.sd`, `vpp.sgt` | SInE in the preprocessing port in place of the formula-level one, which leaves the units in Vampire's order |
| `smt=2` | for `sas=z3`, a theory solver behind the SAT solver, see [avatar.md](avatar.md#equality-and-arithmetic-together-smt2) |
| `max_lits=255` | no limit of 64 literals on a clause, and an input clause over it is not cut into pieces with new names |
| `cts_off=1` | for `cts=off`, forward subsumption without the clause code tree, see [below](#forward-subsumption-without-the-code-tree-cts_off) |
| `cnf=4`, `cnf=5`, `nm` | the lane's own clauses, by Vampire's naming or NewCNF in Vampire's order, see [below](#the-lanes-own-clauses) |

`THVM_FOL_TRACE_GIVEN=1` against Vampire's `--show_active on` shows how
far the two given-clause sequences agree.
`tests/atp/atp_inproc_vampire_activations.sh` checks this on small, mostly random
clause sets, typed ones among them, against sequences stored from Vampire
5.1.2.

The decoder reads the option names of Vampire 5.0.1 and those 5.1.2
replaced them with: `ss=on` is `ss=axioms`, `ss=on:ssat=axiom` is
`ss=included`, and `sos=on:sosts=on` is `sos=all`. `sosat` and the other
values of `ssat` are reported as unsupported.

With `split_entry=1` an input clause waits for its turn in Vampire's
unprocessed queue. On that turn the clauses that entered before it
demodulate it and cut its literals, AVATAR splits what is left, and only
then does it simplify the clauses before it, the order of
`SaturationAlgorithm::doUnprocessedLoop`. A Discount lane has no
simplifying clauses yet and only takes the splits in entry order. The key
needs `vorder=1`. Without it AVATAR splits every input as it is inserted,
before any other clause has simplified it.
`tests/atp/atp_inproc_split_entry.sh` checks an input that the previous
one reduces to a unit, which needs no split.

### The lane's own clauses

A phase clausifies its input once for all its lanes. Vampire clausifies
per strategy, after SInE, and what SInE leaves out changes the clauses: a
predicate no chosen formula uses any more, or uses with one polarity, goes
before Skolemization, so a Skolem function can lose arguments (CSR115+11).
With `cnf=4` or `cnf=5` and `vorder=2` a lane on formula input therefore
makes its own clauses from the parsed formulas (`tools/atp_cli/fof_lane.c`),
in the order of `Shell/Preprocess.cpp`:

1. goal guessing and the SInE levels (`s2a`, `slsq`) read every formula;
2. SInE chooses among the formulas and gives their order, and only then
   the truth constants in them are folded away;
3. unused predicate definitions and pure predicates go, to a fixed point
   (`fof_up_run`, `Shell/PredicateDefinition.cpp`): a definition of `p`
   keeps the half that the other occurrences of `p` can use, the last
   definition of `p` counting, and a predicate of one polarity becomes the
   constant that makes its literals true (`fol_weaken_preds`);
4. naming, NNF, Skolemization and clauses. The parser builds each run of
   `&` or `|` backwards, a name's variables are read right to left, a
   formula's definitions stand before it with the last one first, and its
   clauses stand in the opposite order of their numbers
   (`fol_vampire_order`, `fol_nnf_mirror`, `fof_vpp_formula_numbers`).

`cnf=5` follows NewCNF (`Shell/NewCNF.cpp`), which expands a formula and its
names in one list of clauses and applies the Skolem terms at the end. The
lane still makes the clauses by step 4, whose parts the proof shows, and
`fol_name_newcnf_opts` replays the expansion beside it. Read in the
formula's own variables, with a Skolem term as the variable it stands for,
the clauses of the two are the same (`fof_newcnf_order`). So the lane takes
from the replay the order of the clauses and of their literals, the numbers
of the variables, and the order in which names, Skolem terms and literals
are first built. As in NewCNF, a clause holds a literal once and a clause
with an atom and its negation is left out, so the halves of
`(q(X) | r(X)) <=> (q(X) | s(X))` give two clauses, not four. A formula
where some clause has no partner, such as one past the replay's limit, keeps
the order of step 4; `THVM_TPTP_TRACE=1` names it.

Only the chosen formulas are clausified, and nothing is parsed again. The
phase's clauses are untouched: `g_oe_form` maps the lane's clauses to the
formulas while it runs, and the lane's proof records replace the phase's
only when it refutes. Their texts are written when the proof cites them.
`THVM_TPTP_TRACE=1` prints the number of formulas chosen, of clauses made
and the time this took.

A proof prints step 3 as `unused_predicate_definition_removal` when a
definition was only cut to a half, else as `pure_predicate_removal`.
CheckProof recomputes it from the parent and the predicates the conclusion
lacks (`pc_predicate_removal`): a positive occurrence may only become
`$true` and a negative one `$false`, which the parent entails whatever the
predicate means, and an occurrence under an equivalence refuses the step.

### The order of the input: `vorder=2`

The order in which clauses are picked depends on how the input was read.
Level 2 of `vorder` takes these from Vampire too, wherever the
preprocessing on clauses runs:

- **Clause numbers.** The clauses of one formula are numbered backwards
  (`fof_vpp_formula_numbers`).
- **Sides of an equation.** `Literal::create` puts first the side whose
  term was built first, a term before a variable. The terms are numbered as
  the parser, rectification and Skolemization build them (`fof_terms_walk`),
  and as each preprocessing step adds more (`Vpp.ids`). A step builds the
  terms of its result side by side, so the sides are put in order before the
  first step, and a clause that equality resolution or a definition rebuilds
  gets its numbers and its sides at once (`vpp_number_built`). The search takes the
  table over (`cnf_vgen_take_ids`): an input clause keeps its sides, a
  conclusion gets them from the same numbers.
- **Literal numbers.** Vampire breaks ties between literals by the order in
  which it first built them (`Indexing/TermSharing.cpp:250`). An atom takes
  a number, its negation the next one, and a disequation only one. The
  numbers come from the same walk (`cnf_lit_see`, `Vpp.lits`) and go to the
  search with those of the terms. A conclusion's literals are numbered when it
  is made, also if it is then discarded (`cnf_vg_see_lits`). A leaf of an
  index lists the entries of one clause by these numbers, so they decide in
  which order one clause gives its conclusions (`VtEnt.made`).
- **Variable numbers.** A demodulated, cut or split clause keeps the
  variables' numbers of its main premise (`cnf_settle_vars`), and literal
  selection breaks its last ties by them. A clause with a number past 127 is
  renumbered. Printed proofs therefore have variables such as `X100`.
- **Split parts.** The literals of a part come in the order of Vampire's
  union-find (`fol_components`): the first one, and each later one right
  behind the one it was joined to.
- **Symbols of typed input.** They are numbered where Vampire's parser first
  builds them (`te_first_uses`, `te_symbol_order`, `vpp_number_start`): a
  declared symbol at its declaration, used or not, and a numeral or an
  operation at its first use in the text. So `$less` comes before a constant
  that is declared after the first formula with `$less`. An operation that
  only the normal form holds, as `$less` for `$lesseq`, comes after all
  symbols of the text (`Shell/InterpretedNormalizer.cpp`). The
  precedence breaks its ties by this order, and SInE visits the symbols of a
  formula in it. A problem without arithmetic has these labels in every
  lane, one with arithmetic under `vorder=2`. See
  `tests/atp/atp_inproc_declared_order.sh`.
- **Later symbols.** What preprocessing and search name, as `sF0` or a
  numeral, is younger than the Skolem symbols, though its label is smaller.
  The precedence ranks it so (`fof_symbol_precedence_seeded`).
  A node of an index with more than three children keeps them by age
  (`cnf_set_late_symbols`, `vt_top_cmp`).
- **Arithmetic.** Typed input keeps its formulas and gets Vampire's theory
  clauses, see [typed_first_order.md](typed_first_order.md#arithmetic-as-vampire-reads-it-vorder2).
- **Goal affinity.** Ties of weight and age go to the clause nearer the
  goal (`Kernel/Inference.hpp`): conjecture, hypothesis, axiom of the problem
  file, included axiom. A conclusion has the highest level of its premises
  (`cnf_vq_input_type`, `CNF_MAIN_AXIOM`). The marks of the included formulas
  follow typed input into its translation (`te_carry_included`); a theory
  axiom and a definition that `fdi` introduces count as axioms of the problem
  file.
- **Weights.** A KBO weight scheme by arity or frequency takes its maximum
  over the functions of the whole input. Predicates and numerals weigh 1
  whatever the scheme (`fof_kbo_weights`, `Kernel/KBO.hpp`). See
  `tests/atp/atp_inproc_typed_follow.sh`.

The lanes of the schedules were chosen under level 1 and stay there. Level 2
is what `follow` asks for. `atp_inproc_vampire_formulas.sh` compares the
starting clauses with Vampire's.

## Vampire's passive container: `THVM_FOL_VQ`

`--fol-vq=2` (`THVM_FOL_VQ=2`) replaces the engine's age/weight queue with
Vampire's `AWPassiveClauseContainer`
(`Saturation/AWPassiveClauseContainers.cpp`); `--fol-vq=1` adds Vampire's
literal ordering (below). A clausal lane whose configuration sets `.vorder`
runs mode 2 with `THVM_FOL_VGEN=1` unless the variables are set
(`fof_lane_vampire_order`); the in-process portfolio sets it for the lanes
of `TPTP_VORDER_LANES` (`tools/atp_cli/tptp_portfolio.c`). A lane's
`.vq` asks for mode 1. An explicit `vgen` setting can override generation
without changing the queue. The container:

- The age/weight choice is Vampire's balance: a weight pick subtracts the
  age ratio, an age pick adds the weight ratio, and the first pick is by
  weight.
- The weight is Vampire's (`Kernel/Clause.cpp`): the symbol count without
  the engine's `+1` per literal. `nwc` multiplies non-goal clauses only
  (`Clause::computeWeightForClauseSelection`), and it is 10 unless set, as
  Vampire's default is. `THVM_TPTP_LANE=cfg:nwc=0.68,...` and
  `THVM_FOL_NWC=0.68` read the coefficient as a float, multiply by 100
  and truncate, like `NonGoalWeightOptionValue` in
  `Shell/Options.cpp:2730-2744`. The lane accepts values from 0.01 to
  400. An explicit embedded lane coefficient wins over the environment.
  The older lane spelling `nwc10=7` still means 0.7. For whole tenths
  the two queue keys use their old scale to keep existing weight
  limits valid. At 0.68 the multipliers are 68 for a non-goal clause
  and 100 for a goal descendant.
- The C lane option `rnwc=1` restricts the goal coefficient to descendants
  that still contain a function symbol from a goal. Despite the option's
  long name, constants and functions of positive arity count. Predicate
  heads do not. The search marks functions from both the original and the
  preprocessed goals before loading clauses. The restriction changes the
  weight of a complete clause, leaving inference ancestry, set of support
  and input type intact. An estimate made before a conclusion exists uses
  the parents' ancestry, as in `Saturation/AWPassiveClauseContainers.cpp`.
  The named lane `ueq-v25-23` enables it. The trace regression is
  `tests/atp/atp_inproc_rnwc.sh`.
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
  conclusion's. A generating conclusion takes its premises' ages as they
  were: a conclusion stored earlier in the same activation can simplify
  a premise away, which does not make the later one a simplification
  (`tests/atp/atp_inproc_gen_age.sh`). Reusing an existing AVATAR split
  discards the pending age transfer so the next clause enters the queue
  with its own age.
- Unit-resulting resolution takes one generation regardless of the number
  of resolved literals (`Inferences/URResolution.cpp`, `generateClause`
  and `Kernel/Inference.cpp`, `GeneratingInferenceMany`). The binary
  resolution steps retained for proof replay carry the maximum age seen
  so far. Only the conclusion adds one. Each step retains both parents
  for theory queue ancestry. The ordinary queue keeps its binary ages.

### Lookahead delay

The `lsd` option in an explicit clausal lane gives the number of literal
choices to make before switching to lookahead. Vampire selector 11
(`select=23`) starts with complete selection 10. Selector 1011
(`select=24`) starts with 1010. Both prefer negative equality, then
larger literals, then negative literals, with lexicographic ties. The
complete mode takes the best negative unless all maximal literals outrank
it. Polarity reversal applies to non-equational literals in both phases.

The counter belongs to one saturation. Ordinary clauses with two or more
literals consume one choice on first activation. Units, cached eligibility
queries and the separate total selection of set-of-support axioms consume
none. The startup mark stays with the clause through cache invalidation
and AVATAR component restoration. See `Kernel/LiteralSelector.cpp`,
`Kernel/LookaheadLiteralSelector.cpp` and `tests/atp/atp_inproc_lsd.sh`.

The default is immediate lookahead. Existing portfolio entries keep
their original settings. The decoder emits the delay when replaying an
explicit strategy string.

### Limited-resource admission and deletion

An explicit `lftc` sets the first estimate threshold as a percentage of
the clausal lane's work budget. For example, `cfg:lrs=1,lftc=50` allows
the first update at or beyond halfway. Setup since clausal entry counts
toward this threshold. Only saturation time contributes to the measured
pick rate. Skipped estimates leave the current limits in place.

The native loop samples every 256 steps. Zero allows the first sample
with positive elapsed time. The saved LAT159-1 strategy uses 100, which
Vampire accepts with a warning and which prevents an update before the
work deadline. Omitting the option retains the native one-second warmup.
With `THVM_TPTP_TRACE=1`, explicit settings report `first_update` as a
step number or zero if no update ran.

The decoder ignores this option on Discount and Otter lanes. It marks
clausal limited-resource strategy (LRS) settings approximate. Vampire
samples unprocessed clauses and can require separate time and instruction
thresholds. See `Saturation/LRS.cpp` and the controlled clock samples in
`tests/atp/test_atp_saturation.c`.

A strategy's simulated instruction limit (`sil`) replaces its instruction
limit (`i`) in Vampire's estimate of the clauses still reachable, and a
schedule slice has no time limit of its own, so the instruction estimate
decides. The decoder emits `lrs_horizon=sil/i` on LRS lanes, and the lane
estimates against that multiple of its wall, the first check included;
the lane still stops at its wall. In the 2025 unit equality schedule the
multiple ranges from 1.13 (entry 28) to 675 (entry 20), so LRS discards
little in most entries. Of 16 problems that entries 28, 34, 39, 42 and
45 prove in Vampire, their copies run alone at once and twice Vampire's
budget prove 5 more with the horizon and none fewer.

The clausal decoder approximates explicit `lwlo=on` and `lrd=on` in
LRS lanes with positive age and weight shares.
Both request `lrs_joint=2,lrs_admission=1`. This selects the Vampire
passive order if needed and leaves literal selection alone. The forecast
uses the current balance and consumes each clause once across both
queues. With `lrs_weight_only=1` it sets the age bound to (0,0) after
the simulation, even if the age iterator has no successor. Clauses at
the weight limit survive. See `Saturation/AWPassiveClauseContainers.cpp`
and `cnf_lrs_joint_limits`.

Vampire's queues are sorted, and its simulation walks them from the front
(`simulationInit`, `simulationHasNext`). FindProof keeps a sorted copy
of each passive heap for this walk (`CnfLrsOrder`). A clause pushed
since the last update goes in by binary search. A pop removes the
first entry or an arrival still waiting to merge.

When a tighter limit retires passive clauses, the sorted copies drop
all occurrences of permanently empty slots. Each copy counts how many
of these entries are still in its heap. Their eventual pops decrease
the count. The heaps retain their order and the proof still has its
premises. Picked or temporarily inactive clauses stay in the copies
because they can return to the search.

If a copy loses track of its heap, for example after an age queue
rebuild or a failed allocation, the next update sorts that heap afresh
and checks that both copies hold the same live clauses. Between rebuilds
a look ahead from each cursor determines whether a live clause remains
past its head.

Each simulated pick advances just the queue chosen by the current
age-to-weight balance. Both orders contain the same live clauses.
A pick through either one marks the clause for both, so a cursor can
wait until its own turn to skip it. The two cursors advance to the first
unselected clause at the cutoff. The successor test still counts an entry
beyond that point even if the other queue picked it. Clause numbers
break ties in both orders, so repeated copies of the head are adjacent.
One 16-bit word per clause stores the update stamp and the queue marks.
The marks clear on stamp wrap. `tests/atp/test_fol.c` checks each
horizon against a direct scan and repeats updates through a wrap.

With `lrs_joint=2`, a positive literal or SInE split queue can
forecast its own age and weight cutoffs. The split levels may be
nested, layered or disjoint. Each leaf keeps two sorted orders,
merges new entries and retires real heap pops from the front.
`cnf_sq_lrs_tick` resets only the cursors and balances for a fresh
walk. It uses the real selection rule, including the fallback when
the chosen bucket is empty. One pick marks every copy of a clause.
Each leaf takes the first unpicked head in both orders, checking for
a successor among the original live entries. Exhausting an order
removes its cutoff.
See `PredicateSplitPassiveClauseContainers.cpp:246-330` and
`AWPassiveClauseContainers.cpp:280-422` under `Saturation/`.

The weight-only unit equality strategies `ueq-v25-28` and
`ueq-v25-39` use Vampire's default first check at five percent of
the simulated limit (`Shell/Options.cpp:1142`). Their simulated limits
are 16000/14198 and 64000/32929 times the respective slice budgets.
For a short probe the first estimate can therefore happen well before
one second. Both strategies can retire passive clauses when a limit
tightens.

The unit equality strategy `ueq-v25-34` combines SInE ages with
`nwc=0.68`, preordered backward demodulation, forward ground joinability
and the transformation of all goals. The limited resource search uses
a horizon of 32000/3813 seconds with its first check at five percent.
On RNG004-10 the weight matters. Rounding it to 0.7 changes the
activation after the first 212 clauses. At 0.68 all 821 activations
agree with Vampire after variable renaming and equation orientation.

The named unit equality strategies `ueq-v25-42` and `ueq-v25-43` use
a SInE split with cutoffs 4 and 5 respectively. Both start estimating
at five percent of their simulated instruction horizon and use joint
admission with both age and weight. They leave existing passive clauses
in place when a limit tightens. The clock affects which inferences
survive. A trace collected with a longer wall can follow a different
sequence even before the shorter wall expires.

A complete clause fails only if all its eligible leaves reject it.
During superposition the number of positive literals is a lower bound,
so the test considers higher buckets even for disjoint splits. The
first AVATAR guard clears the entire forecast. Unsupported combinations
leave all split limits open. These include split queues with retroactive
deletion, split-set weights, a theory or ground-unit split, and the
legacy two-tier SInE selector. A missing workspace also leaves the
limits open. Any actual discard prevents a saturation claim.
`fol/sat-lrs-split-coverage` compares the forecast for every prefix
against actual selection in a second state. The adjacent tests cover
admission, early superposition checks and a substitution that creates
an additional redex. `tests/atp/test_atp_recover.c` also forces each
workspace allocation to fail in turn and retries with the same heaps.

Mode 2 tests new conclusions after normalization. With
`lrs_retroactive=1` a tightening limit also retires eligible passive
clauses. Ordinary selection never discards an old clause in this mode.
The existing histogram and joint mode 1 retain their lazy pop behavior.
Any loss blocks a model claim from queue exhaustion.

Under Vampire's generation order (`vgen`) mode 2 follows Vampire's
limit checks more closely:

- The limits are updated as clauses leave the unprocessed queue, at each
  500th pop and at each 51st while a limit holds, from the eleventh
  activation on (`LRS::poppedFromUnprocessed`, `Saturation/LRS.cpp:40-73`;
  `cnf_vg_lrs_popped`). Each successful passive selection counts at
  once, including a clause dropped before generation. The eleventh
  selection can therefore trigger an estimate while its own conclusions
  leave the queue (`Saturation/SaturationAlgorithm.cpp:1280-1297`).
  Input preprocessing happens before the first selection.
- A new conclusion past every limit is dropped before forward
  simplification (`lrs_preemptive_deletes`,
  `Saturation/SaturationAlgorithm.cpp:906-914`), so its unsimplified
  weight decides, as in Vampire.
- A superposition past the age limit is not built when lower bounds on
  its weight, from the premises and the weights of instances, pass the
  weight limit, and is dropped while its literals are built once they do
  (`Superposition::earlyWeightLimitCheck` and
  `performSuperposition`, `Inferences/Superposition.cpp:206-470`;
  `cnf_vg_lrs_early`).
- Goal descendants are not spared: their smaller weight coefficient is
  their only preference.

On LAT072-1 under Vampire's L01 strategy (`lrs+10_5 ... lwlo=on:lrd=on`)
the old cadence made 3 limit updates in 7 s and dropped no clause: the
admission test spared every clause with a goal or hypothesis bit, and
every clause had one. Vampire drops about 175,000.

The decoder reports these mappings as approximate. Outside `vgen`,
active clauses and goal descendants are protected, and the time estimate
uses the native loop cadence. With ordinary AVATAR enabled, admission
filters only units.
The first guard clears both limits. Vampire AVATAR and the engine's
SInE age coefficient (`s2a_coeff`) require different forecasts.
Vampire's `s2a=on` only sets the input clauses' ages to their
SInE levels (`addInputClause`, `Saturation/SaturationAlgorithm.cpp:
596-608`), which the forecast reads like any other age. See
`tests/atp/test_fol.c` for fixed budgets and `tests/atp/atp_inproc_lrs.sh`
for strategy decoding and strict replay.

### Unit-only backward subsumption

Vampire's `bs=unit_only` maps to `bs_unit=1`. Only a unit can delete
stored clauses by subsumption. The stored clause can have any width.
This setting requires forward subsumption and is independent of
backward subsumption resolution (`bsr`). An empty clause still removes
the clauses of a refuted AVATAR branch. The separate controls follow
`Inferences/BackwardSubsumptionAndResolution.cpp`.

The fixture in `tests/atp/atp_inproc_bs_unit.sh` uses both a unit and a
two-literal subsumer. With subsumption off, both targets survive to
resolve. In unit-only mode just the target of the two-literal subsumer
survives. Full subsumption removes both targets.

### Conditional forward subsumption resolution in AVATAR

An explicit lane with `avatar=1,vavatar=1,fsr=1,vav_fsr=1` may shorten
a newly generated clause using a side clause that depends on additional
active AVATAR components. This happens before splitting. A side that
needs no additional assumption takes priority. The shorter clause inherits
the union of the premises' assumptions. The original waits until the
simplifying side loses a guard and the original's own guards are active
again, following `Saturation/Splitter.cpp:1314-1380`.

For example, given `q(a)` and a temporary `~q(a)` under a component,
the empty clause refutes only that component. The proof cites both
premises. The given-clause trace records the stored original and the
side clause in `[TG] park`. See `tests/atp/atp_inproc_vav_fsr.sh`.
The setting defaults to off and works independently of `otter_fsr`.

### Forward subsumption when AVATAR selects a guarded clause

Use `avatar=1,vavatar=1,discount=0,vav_pick_fs=1` for one additional
forward subsumption check before a guarded clause's first activation.
The Otter loop processes each generated inference immediately. A later
sibling can have fewer assumptions and subsume an earlier passive
clause. Vampire drains a stack into the unprocessed queue before forward
simplification (`Saturation/SaturationAlgorithm.cpp:813-834,1189-1207`).
This native option addresses redundant selections without changing
generation order. A skipped selection still costs a queue turn and step.

A live subsumer under a subset of the selected clause's assumptions
retires the selected clause. The trace records both identifiers in
`[TG] pick-subsumed`. Mode `vav_pick_fs=2` also allows a subsumer
with additional currently true assumptions to park the selected
clause temporarily (`[TG] park`). It can return when the
subsumer's assumptions no longer hold. The final model still needs
coverage for active parked clauses. Both modes exclude component
targets, reactivations and proof-only witnesses. The option defaults
to zero and respects `fs_off=1`.

### Forward subsumption without the code tree (`cts_off`)

A lane that follows Vampire finds the clause that subsumes a new one, or
cuts one of its literals, with Vampire's clause code tree
(`src/fol/clause_tree.c`): one walk matches all literals of the stored
clauses at once. Under `cts=off` Vampire asks two substitution trees
instead and checks each clause it finds by itself
(`Inferences/ForwardSubsumptionAndResolution.cpp:64-210`). `cts_off=1`
does the same (`src/fol/fwd_subs.c`). One tree holds the units, the other
each longer clause under its literal of the most weight less distinct
variables. The order of the search is Vampire's: a unit that subsumes, a
longer clause that subsumes, the first longer clause met that cuts a
literal, a unit that cuts, and a longer clause found by the literal it
cuts.

The option matters on clauses with many like literals. The walk of the
code tree tries their matches one after another, exponentially many in
the clauses of `LCL664+1.015`, which chain twelve and more literals
`~r1(X,Y)`. The matchers of `src/fol/_.c` first rule out the literals
without a candidate.

### Backward subsumption by instances of one literal

A lane that follows Vampire finds the stored clauses that a new clause
subsumes, or cuts a literal of, with Vampire's
`BackwardSubsumptionIndex`: one substitution tree of every literal of
the clauses that simplify (`src/fol/bwd_subs.c`, after
`Inferences/BackwardSubsumptionAndResolution.cpp:54-210`). The query is
the literal of a unit, or the heaviest literal of a longer clause. Its
instances give the candidates, then the instances of its complement give
those that only a cut can shorten. A unit needs no further check, a
longer clause is matched against each candidate once. The
simplifications found last apply first, as Vampire lists them.

Other lanes scan the literals that share the first literal's predicate
and leading symbol. On clauses with many like literals nearly every
stored clause is then a candidate, and matching them was most of the
time on `LCL564+1`, `LCL534+1` and `SET817+4`. The test
`fol/backward-trees-match-pairwise-subsumption` compares the index with
a check of every pair.

### Forward subsumption when AVATAR restores clauses

With `avatar=1,vavatar=1,discount=0,vav_thaw_fs=1`, a parked clause
returning to the passive queue for its first activation goes through
forward subsumption again. Vampire returns frozen clauses to the
unprocessed queue in `Saturation/Splitter.cpp:1625-1645` and runs forward
simplification in `Saturation/SaturationAlgorithm.cpp:1186-1212`. This
option implements the subsumption part of that pass.

A live active or passive clause may subsume the returning clause only
if its assumptions are a subset of the returning clause's assumptions.
The trace records both clause identifiers in `[TG] thaw-subsumed`.
The engine keeps the subsumer as the reason for retirement. Clauses
still parked and records kept only for proof output cannot serve as
witnesses. Component clauses and previously activated clauses retain
their ordinary restoration behavior.

This option defaults to off. It respects `fs_off=1`. Discount already
checks forward subsumption at selection. In
`tests/atp/atp_inproc_vav_thaw_fs.sh`, two copies of `q(a) | t(a)`
wait on a temporary `~q(a)`. Only the first returns to the queue when
the branch closes. The refutation still cites the original branch
conflict and replays against the same seven inputs.

### Passive side clauses in Otter

With `discount=0,fsr=1,otter_fsr=1`, forward subsumption resolution can
use a retained passive clause before the first activation. For example,
the two pending units `p(a)` and `q(a)` reduce `~p(a) | ~q(a)` to the
empty clause in two resolution steps. The index and scan paths both
exclude proof-only parents, parked clauses and retired clauses. The
ordinary assumption checks still govern each reduction. See
`tests/atp/atp_inproc_otter_fsr.sh`.

This option is independent of passive equation rewriting. The default,
Discount and lanes with forward subsumption resolution disabled retain
their existing behavior.

### Passive equations in Otter

Set `otter_fd=1` on an explicit `discount=0` lane to let a retained
unit equality simplify later conclusions before the queue selects it.
This follows Vampire's simplifying clause container in
`Saturation/Otter.cpp:31-83`. Inputs enter the rewrite index before
selection. Generated equations enter after retention and backward
simplification. Activation keeps the same index entries. Proof-only
parents, retired clauses and parked rules cannot rewrite a target.
The existing ordering, assumption checks and `fd_mode` still apply.
Forward ground joinability also reads this index when enabled.

With `otter_fd=2`, a backward rewrite also passes through forward
demodulation before entering the queue. Vampire sends a replacement
back through the unprocessed queue in
`Saturation/SaturationAlgorithm.cpp:993-1019,1183-1201`. Here the
retained equation joins the rewrite index before the backward pass.
The old target is retired or parked first. Each further rewrite must
use assumptions contained in the union of the two original premises.
The replacement keeps its main premise's age under Vampire queue
ordering. Proof output records the intermediate clause and each
additional equation separately.

Newly retained unit equations can in turn simplify earlier clauses,
as in `Saturation/Otter.cpp:64-69`. Mode 2 processes these backward
replacements in store order, one generation at a time. After 16
generations any further replacements stay queued for selection.
Disabling forward demodulation disables this extra pass too.

Under Vampire's generation order (`THVM_FOL_VGEN`, a lane's `.vorder`)
mode 2 also covers the input clauses. Vampire passes each of them
through forward simplification on its way into the passive container
and lets a retained one simplify those already there
(`Saturation/SaturationAlgorithm.cpp:1186-1213`), so the input is
rewritten by its own unit equations before the first selection: a
hypothesis `g(f(a)) = c` beside a definition `f(a) = b` is never
selected as read. The entry pass of `src/fol/vgen.c`
(`cnf_vgen_entry`) does the same after its subsumption check. It takes
the clauses in the order Vampire's unprocessed queue hands them over,
which Vampire's preprocessing port records (`vpp_entry` in
`tools/atp_cli/vampire_pp.c`, passed by `cnf_set_entry_order`): the
input list last to first, and that list starts with the goal
transformation's definitions. The order decides which simplification
applies: a clause that enters after a commutativity axiom meets it
under forward demodulation, one that entered before only under
backward demodulation, which `bd=preordered` restricts. Without a
recorded order the pass takes the clauses last stored first.

The default and Discount lanes keep activation-time registration.
In `tests/atp/atp_inproc_otter_fd.sh`, resolution generates
`g(f(a)) != g(a)`. The pending equation `f(a) = a` rewrites it,
and equality resolution closes the proof before the equation is
selected. Strict replay checks both parents against the original input.
In the second fixture, backward rewriting replaces `f(a)` with `a`
inside `h(g(f(a)))`. Mode 2 uses the pending `g(a) = a` to queue
`h(a) != h(a)` directly. Removing the second citation fails replay.
A third fixture replaces `g(g(a)) = f(b)` with `g(g(a)) = b`. That
equation then rewrites `h(g(g(a))) != h(b)` before selection. Strict
replay rejects a proof that skips the intermediate equation.

### Filtering one-way matches

The clausal engine in `src/fol/sat.c` records each clause's symbols
and fixed function edges in one 64-bit mask. An edge records the
parent function, argument position and child symbol. For instance,
`h(f(X),Y)` requires an `h` with `f` in the first position. Replacing
variables preserves that edge. Positions directly under an atom are
omitted so that exchanging the sides of an equality preserves the mask.
A term beyond the traversal depth limit sets every bit.

Forward and backward subsumption and forward subsumption resolution
can skip candidates missing a required bit. Indexed backward
demodulation checks each direction of a unit equation separately,
even when both sides use the same index bucket. The full matcher
still checks variable bindings and equality sorts on surviving
candidates. Hash collisions can only retain extra candidates.
The same rule applies while loading active axioms. The scan path
for backward demodulation serves as a reference in
`tests/atp/test_fol.c`.

At each rewrite position, a constructor pattern requires the same
constructor label on the target. A mismatch skips the substitution
table and matcher at this position. The traversal still checks the
children. Variable patterns go directly to the matcher, which also
checks arity and repeated variables when the labels agree.

### Retrieving instances for backward demodulation

Vampire finds the clauses a new unit equation can rewrite by asking
its `DemodulationSubtermIndex` for instances of the left side
(`Indexing/TermIndex.cpp:171-213`). The engine keeps the same
subterms in a discrimination tree, `src/fol/dtree.c`. Every
non-variable subterm of a stored clause is entered as its symbols in
preorder, each variable as one wildcard, cut after 24 symbols. A
query follows the symbols of the left side and lets each of its
variables skip one whole stored term. Repeated variables are not
compared and a cut term is accepted, so the tree returns a superset
of the clauses with an instance.

The label bucket of the left side still fixes the order in which
candidates are tried. The tree only removes candidates from it, so
the given-clause sequence is unchanged, which the traces of four unit
equality problems confirm with the time-based limit off. A lane whose
limits depend on elapsed time (`lrs=1`) can still take another route,
because it runs faster. `THVM_FOL_BDEM_TREE=0` turns the tree off.

### Retrieving generalizations for forward subsumption

Forward subsumption and forward subsumption resolution list every
stored clause under one anchor literal. The bucket key holds the
predicate, the sign and the root symbols of the first two arguments,
so with few function symbols most unit equations share a bucket and
each new clause walks it. Two more trees of the same kind, one per
sign, hold the anchor atoms. A query asks for the stored atoms that
may generalize a literal of the new clause, and an equation is also
asked with its sides exchanged. These two trees number the variables
of a stored atom by first occurrence (a perfect discrimination tree):
a variable takes one whole subterm of the query where it first
occurs and must meet the same subterm at each later place, so up to
the cut the answer holds only true generalizations, as Vampire's
substitution trees do. Under one wildcard for every variable, a
stored `f(X,f(X,Y))` came back for every `f(a,f(b,c))`; on LAT072-1
that was 22 failed matches per query. Each returned clause still
goes through the unchanged subsumption test, as the walk meets it,
and the first subsumer ends the walk (Vampire stops there too,
`Inferences/ForwardSubsumptionAndResolution.cpp:90-140`).

A path through the tree binds a prefix of the numbered variables.
Each wildcard descent extends that prefix or checks a binding. Returning
to the parent restores the prefix length. Constructor edges follow all
wildcard alternatives, so the walk takes them in a loop and shares one
bounded array of pending arguments. A node has separate lists of
variable and constructor children. The ninth constructor promotes all
its constructor siblings into the shared hash table. Smaller groups
remain in their lists. When a skip or a wide application needs both
lists, it merges them in descending node number to preserve the original
visit order. `fol/discrimination-tree-order` checks the first visitor
stop, the remaining alternatives and the switch to hashed lookup.

The candidates now come in tree order, not bucket order, so which of
several subsuming clauses is reported can differ. The given-clause
sequences of six unit equality problems are unchanged over 200 to
4200 given clauses with the time-based limit off.
`THVM_FOL_FSUB_TREE=0` restores the bucket scan.

Discount also queries the trees when AVATAR permits a subsumer under
extra assumptions. A miss or an unconditional match ends the tree
lookup. If only conditional matches remain, the anchor buckets decide
which subsumer to keep. This preserves the order in which parked
clauses return when the Boolean model changes.

Subsumption and subsumption resolution read target literals in place.
Only a pattern variable can bind. For example, matching `p(X,X)`
against `p(f(X),X)` fails because the second occurrence must match the
same term as the first. The target's `X` stays rigid even when its number
equals the pattern variable's. This saves a renamed copy for each stored
clause and each forward query. Binary unification still renames its
premises apart. See `fol/subsumption-rigid-query` in `tests/atp/test_fol.c`.

Under `vav_queue` a query goes to Vampire's own index instead, its clause
code tree (`src/fol/clause_tree.c`, `Indexing/ClauseCodeTree.cpp`). One
query answers both questions: the first stored clause it meets either
subsumes the new one or cuts one of its literals, and which comes first
follows from the shape of the tree, which depends on the order of
insertions and removals. `fol/clause-tree-matches-pairwise-subsumption` compares it with the
subsumption test on random clauses.

A generalization query walks the whole query term, so only the stored
side is cut. Forward demodulation uses the same query on a tree of
the rules' left sides, one entry per rule slot, in place of the label
and argument buckets (Vampire's `DemodulationLHSIndex`,
`Indexing/TermIndex.cpp:215-250`). The lowest matching slot still
wins, so the answer does not depend on the order in which the tree
returns candidates. `THVM_FOL_DEMOD_TREE=0` restores the buckets.
Under `THVM_FOL_VGEN` the order matters, and forward demodulation asks
Vampire's code tree instead (see the generation order below).

## Ordering checks of unorientable rules

An unorientable equation rewrites an instance only when the instance
of its left side is greater than that of its right side. Vampire
answers that from a term ordering diagram per demodulator
(`Kernel/TermOrderingDiagram.cpp:75-142`, on by default as `fdtod`):
the comparison of the two sides is expanded once into nodes that read
only the substitution. `src/fol/tod.c` keeps the part of the
Knuth-Bendix diagram (`Kernel/TermOrderingDiagramKBO.cpp:22-106`)
that decides most instances:

- the weight difference of the two sides as a constant plus one
  coefficient per variable, evaluated on the weights of the bound
  terms, with the variable condition read from the same pass
  (`Kernel/TermOrderingDiagram.cpp:103-136`);
- on a weight tie, the precedence of the two top symbols, or, for
  equal top symbols, a comparison of the first argument pair whose
  instances differ.

The record is built the first time its rule matches. A rule whose
right side has a variable of its own never fires. The answer is the
one `thvm_kbo` gives on the built terms; a rule the record cannot
describe (more than 16 variables, a variable right side on a tie)
falls back to that comparison. Backward demodulation builds one record
per query and direction of the new rule, renamed apart, and uses it for
every instance the index returns.

An unorientable equation demodulates only from a side that holds every
variable of the other, and from side 0 alone when swapping its sides
gives an instance of itself, as in Vampire's
`EqHelper::getDemodulationLHSIterator` (`Kernel/EqHelper.cpp`). The
other directions could never fire; the forward index (and forward ground
joinability, which reads it) leaves them out, as Vampire's
`DemodulationLHSIndex` does.

The clausal engine compares under KBO without the per-term memo of
`src/kbo/_.c` (`thvm_kbo_nomemo`), walking the subterms where the two
sides differ once, as Vampire's `KBO::State::traverse` does
(`Kernel/KBO.cpp`). The memo pays off in completion, where the same
cells recur across compares; the clausal engine compares terms it has
just built, so the memo seldom hits and each miss pays a fill. The
diagram adds each bound term once, times its variable's coefficient.
Bound terms are subterms of stored clauses, but serving them from the
memo measured no faster.

At a weight tie with equal top symbols, each argument pair carries
two flags for which sides still need substitution. The Knuth-Bendix
and lexicographic path orderings share this operation in
`src/fol/bound_pair.c`. For a Knuth-Bendix comparison, the diagram
accumulates the two weight and variable balances from the rule and
the matched images. A negative variable balance excludes both greater
and equal. Only equal arguments lead to the next pair. Once both
sides are images, the ordinary iterative comparator takes over.
Only the bounded rule can make the walk recurse. No argument instance
needs a temporary heap cell.

Under the lexicographic path ordering the diagram is a set of nodes
(`Kernel/TermOrderingDiagramLPO.cpp:21-120`), each comparing a
subterm of the left side with a subterm of the right side and leaving
by one of three exits for greater, equal and neither. The first visit
expands a node. If the two subterms compare the same way under every
substitution it goes straight to that exit. If one is a variable, the
node can become a leaf. Otherwise the top symbols determine the chain of
argument comparisons. A rule keeps at most 48 nodes. Any node that
would exceed the limit also stays a leaf.

A leaf follows Vampire's one-way comparison
(`Kernel/TermOrderingDiagram.cpp:99-101`, `Kernel/LPO.cpp:76-79`).
The two sides carry separate flags, as in Vampire's `AppliedTerm`
(`Kernel/SubstHelper.hpp:57-103`). Each flag is set until the walk
reaches a variable on that side. The walk reads its image once and
clears the flag while descending into it. If the same compound occurs
as an image and as a rule subterm, the two handles alone no longer
establish equality. Both sides must have the same flag as well.

This comparison builds neither instance. A less-than result and an
incomparable result take the same exit. Partial precedences, ties
between distinct symbols and the recursion limit fall back to
`thvm_lpo` on the two built instances. `tests/atp/test_fol.c` checks
both the greater and equal exits against that ordering, including
an image that shares a handle with the other side.

After the first traversal an incoming branch points straight to the
next comparison or answer. Other branches can still share the old
forwarding node. They take the same shortcut on their first visit.
A collection invalidates the whole diagram, including its entry point.

With total precedence, a new branch records the comparison and exit
that led to it. On a variable comparison's first visit, the diagram
uses the [partial order on this path](term_partial_order.md) to check
whether the previous exits already decide this one. If so, it can
skip the leaf for every substitution reaching that branch. Older
continuations can be shared, so the diagram never extends their paths
with facts from just one caller.

`THVM_FOL_DEMOD_DIAGRAM=0` turns the records off.

### Function definition introduction

With `THVM_TPTP_LANE=cfg:vorder=1,sup=1,fdi=128` the untyped clausal
engine names recurring terms during search. Zero disables this feature.
An explicit lane can also use `sup=1,vgen=1,fdi=128` to keep the ordinary
queue. The parser rejects a positive threshold with `vgen=0`.
The threshold is a cumulative symbol count. It is independent of the
preprocessor's removal of function definitions (`vpp.fde`).

`src/fol/fdi.c` follows Vampire's
`Inferences/DefinitionIntroduction.cpp:24-190`. When a clause enters
the passive set, the engine visits its nonvariable subterms, visiting
the last argument first. It skips terms of the form `f(X1,...,Xn)` with
distinct variables. Each remaining term joins the first entry for its
function whose least general generalization still passes that test.
Repeated disagreements get the same variable. For example, `f(a,a)`
and `f(b,b)` generalize to `f(X,X)` with total weight six. A threshold
of six requires another occurrence.

On crossing the threshold, the entry leaves the table. The first
occurrence of each such generalization creates a unit equality defining
a fresh function of its variables. The definition has age zero and
receives its clause number immediately. The next activation emits it
after the other conclusions. Unmodified definitions do not feed back
into the index. The index stores flat symbols and variable numbers so
that heap collection and clause retirement cannot invalidate an entry.

`THVM_FOL_TRACE_NEW=1` shows the generated units with the label
`[function definition]`. Only definitions used by the final derivation
appear in the proof. Each carries an `introduced(definition,...)`
source with its fresh name. The strict checker verifies the definition
and replays its uses. Lemmas depending on a local definition stay in
that search. See `tests/atp/atp_inproc_fdi.sh` for a nested example and
a name collision rejected by the checker.

### Forward ground joinability

A positive unit equation is redundant when, under every total order of
its variables, its two sides rewrite to one term by older unit
equations. With `fgj=1`, a lane in Vampire's generation order runs
Vampire's test (`Inferences/ForwardGroundJoinability.cpp:65-192`) on
the clause the queue selects, where Vampire runs it in every
saturation algorithm (`Saturation/SaturationAlgorithm.cpp:1300-1313`).
A joinable clause is retired and the selection still counts as a
step. `src/fol/fgj.c` is the port:

- The orders are not listed up front. The test keeps a partial
  [ordering of the clause's variables](term_partial_order.md) (`Kernel/TermPartialOrdering.cpp`,
  `Kernel/PartialOrdering.cpp`), empty at first, and one equation to
  join under it.
- When the two sides have one shape, the variable pairs that would
  make them the same term are split on: the case where all of them
  are equal is done, and every other case goes on with the same
  equation under a longer ordering.
- Otherwise the first subterm, in the order of Vampire's
  `NonVariableNonTypeIterator`, that an older unit equation rewrites
  is rewritten. An oriented equation always may. An unorientable one
  may when the ordering of the variables can be extended so that the
  instance of its left side is the greater
  (`TermOrderingDiagram::extendVarsGreater`): the rule's diagram is
  walked on its sides as they stand, each open node is answered by the
  comparison of that node's two terms under the match, and a
  comparison of a variable with a term branches on the variable pairs
  that settle it, in Vampire's order. The constraints the first
  successful walk added become a split: where they hold the rewritten
  equation goes on, anywhere else the equation as it was does.
- The clause is joinable when every case ends in an equation with two
  identical sides, within 500 steps (`ITERATION_LIMIT`).

A split clause remains stored as the record its components came from.
Only the components can supply rules. Like Vampire
(`Indexing/TermIndex.cpp:118-147`), this check reads the same code tree
as forward demodulation. It uses each matcher's variable bindings and
stops on the first successful extension. This order matters. Given
commutativity, `f(a,Y) = b` and `f(X,X) = X`, in that insertion order,
commutativity cannot rewrite `f(a,a)`. The alternative on the second
argument precedes the one on the first, so the result is `a`.

If the index is unavailable or incomplete, the test scans the stored
rules in registration order. Neither path cuts off after a fixed
number of candidates. A stale or ineligible match cannot hide a later
one. The partial ordering closes to a fixpoint of the composition
rules. A test that would need more than 16 terms in one ordering, 768
diagram nodes or 16 constraints for one rewrite keeps the equation.

Lanes outside Vampire's generation order keep the earlier test on new
clauses (`cnf_fgj_tautology` in `src/fol/sat.c`): up to three
variables, the strict orders only, decided on ground instances.
`tests/atp/atp_inproc_fgj_select.sh` holds the selection-time test to
Vampire's given clauses on RNG130-1.

### Subsumption demodulation

The opt-in `fsd=1` pass in `src/fol/fsd.c` uses an active non-unit
equality with a matching context. For example, given `p(X) | f(X)=X`,
it simplifies `p(a) | q(h(f(a)))` to `p(a) | q(h(a))`. The two
premises are cited in the `subsumption_demodulation` proof record.

The index retrieves side clauses by the symbol and polarity of a
context literal. The matcher assigns each context literal a distinct
target occurrence under the same substitution. It backtracks if the
remaining literals offer no valid rewrite. Only unmatched literals can
be rewritten or establish that the instantiated equality is smaller.
The replaced term must strictly decrease. All identical occurrences
in the chosen literal change together, following Vampire's
`Inferences/ForwardSubsumptionDemodulation.cpp` and `Kernel/EqHelper.cpp`.

The forward pass checks generated and selected clauses independently of unit
demodulation and subsumption resolution. Only live side clauses whose
assumptions are included in the target can simplify it. Sort-indexed
equalities are excluded. The decoder marks this approximation explicitly.
Each premise pair gets up to 65,536 context and term visits. Exhausting
the bound leaves the current clause intact. The proof and countermodel
fixtures are in `tests/atp/atp_inproc_fsd.sh`.

The independent `bsd=1` switch reverses the lookup. A selected
non-unit clause can simplify an already active target. Otter also
checks newly queued sides and includes passive targets. Discount
requires the target to be picked and activated, so a clause returned
to the queue by an AVATAR model change waits until its next selection.
The backward subsumption index supplies a snapshot of candidate IDs.
A sweep skips parked clauses, protected split components and targets
whose assumptions do not include the side's assumptions. The replacement
is queued before the target retires and inherits its age under Vampire
queueing. Both directions cite the equality premise first.

The backward pass shares the forward matching bound and term ordering.
It leaves whole-clause subsumption to the separate subsumption pass.
The decoder marks both directions approximate and excludes ALASCA
and unsupported term orders.

### Global subsumption

The opt-in `gs=1` pass in `src/fol/gs.c` processes the input stack in
reverse order, then checks retained and selected clauses. It assigns
propositional names to atoms after a single injective variable renaming
per clause. The renaming follows the sorted traversal in Vampire's
`Kernel/Grounder.cpp` using native symbol numbers. The solver leaves
the original literal order intact.

The pass assumes complements of target literals and propagates units.
On conflict it traces the reasons back to the assumptions. If some
assumptions were unnecessary, it tries removing the rest one at a time.
The replacement inherits the target's age, goal and assumptions. Its
`global_subsumption` record cites the target and the supporting clauses
used by the final conflict. Proof replay checks entailment from those
premises. Quantified conclusions can require bounded first-order search.

Only supports whose assumptions are included in the target can contribute.
Split components and indexed active clauses can supply reasons but cannot
be replaced. The splitter retains responsibility for guarded empty clauses.
The pass skips arithmetic and sort-indexed equality. It bounds grounding
at depth 64 and 4,096 nodes per clause, propagation at 262,144 row visits
per target and proof attribution at 512 additional parents. An interrupted
probe cannot justify a reduction. The decoder marks this mode approximate.
The scheduling and names can differ from Vampire's. See
`tests/atp/atp_inproc_gs.sh` for ground and quantified replay controls.

### Inner rewriting

With `irw=1`, `src/fol/irw.c` uses the first strictly ordered disequality
that can simplify another literal. For example, in
`f(X) != X | p(f(X),f(X),f(Y))`, the predicate matters only when
`f(X) = X`. The result is `f(X) != X | p(X,X,f(Y))`. The variables
belong to the same clause. Rewriting an instance such as `f(a)` or a term
with a different variable would be unsound.

Each pass replaces all exact occurrences and keeps the disequality.
A newly exposed match requires a separate pass and proof record.
The solver limits each chain to 16 rewrites. A positive reflexive
equality discards the tautology. Negative reflexive equalities have
separate equality resolution records. Each `inner_rewriting` step cites
one parent and inherits its age, goal mark and assumptions. The checker
replays the entailment with inner rewriting disabled.

The pass applies at admission and selection. Indexed active clauses and
guarded components retain their identity. Input equality resolution uses
the live replacement while proof attribution keeps the original input.
Global subsumption normally runs first. With eager AVATAR splitting,
inner rewriting runs before splitting and can precede global subsumption.
The decoder marks this mode approximate because scheduling can differ
from Vampire and the pass skips arithmetic and sort-indexed equality.
See `tests/atp/atp_inproc_irw.sh` for nested and generated rewrites and
negative replay controls.

## Vampire's split passive queues

Explicit `plsq=on`, `slsq=on`, `avsq=on`, and `thsq=on` nest queues by
positive literal count, formula SInE level, the number of AVATAR
assumptions, and theory ancestry, in that order. The cutoff list (`c`)
places a clause in the first
eligible queue, and layered membership (`l`) also places it in later
queues. The ratios (`r`) govern round-robin picks. An empty queue
passes the pick right, then left. Each leaf uses the existing age and
weight comparisons. Derived clauses use the minimum SInE level of
their premises for queue membership.

The local `gusq=on` extension adds a ground unit split inside the
other queues. A clause with one literal and no variables has score
zero. All other clauses score one. By default the buckets are disjoint
and receive equal turns. For example, `avsq=on,avsqc=0,gusq=on` gives
unconditional ground units a turn independently of heavier quantified
clauses and conditional AVATAR components. This does not change symbol
counts, literal eligibility or the age and weight rules within a bucket.

The theory-ancestry score is `thsqd * theory_leaves - all_leaves`.
The typed translator marks its generated theory axioms independently
of proof recording. Preprocessing preserves the marker of the main
input source. A simplification keeps the score of its main premise.
A generating inference adds its parent scores, counting both paths
to a shared ancestor. The default theory queue uses denominator 8,
cutoff 0, equal ratios, and layered membership. Set `thsqd=64,thsqc=16`
to use denominator 64 and cutoff 16 in an explicit in-process lane.

Use `--fol-sq=plsq=on:slsq=on:slsqc=1:slsqr=13,1` or explicit
in-process lane settings `cfg:...,plsq=on,slsq=on,slsqc=1,slsqr=13/1`.
Numeric `slsq=N` still selects the legacy two-bucket queue on its own.
The given-clause trace includes `[TSQ]` selections with zero-based
bucket numbers and the clause's feature value.

`nicw=on` adds one to the clause selection weight for each AVATAR
assumption before applying the non-goal weight factor
(`Kernel/Clause.cpp`). It can be enabled by itself or with split
queues. The given-clause trace adds a `[TW]` record showing the literal
weight, assumption count, original key, and adjusted key for each pick.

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

For an in-process clausal lane, `cfg:s2pl=1` gives predicates closer to the
goal higher priority (Vampire `s2pl=on`). Mode `2` prefers distant predicates
(`s2pl=no`). Mode `0` is off. Both active modes require standard `lcm` and
select Vampire literal ordering without changing the passive container,
generation order or clause ages. The saturation guard applies in both modes.

The first SInE frontier visits seed symbols at level 1. Each round advances
the bound by one, up to 255. Unseen and fresh predicates use the final bound.
Equality stays lowest. Within each predicate class, the rank increases with
`bound - level` in mode 1 and with `level` in mode 2. A tie uses the existing
literal comparison. The input formulas, tolerance `s2at` and generality
threshold `s2agt` are shared with formula ages and the SInE split queue.
`THVM_FOL_TRACE_GIVEN` prints the raw predicate levels and bound.
The lane requires the original formula records and a single role and
arity per input symbol name. It skips ambiguous signatures because the
reader assigns one label per spelling.

This follows the ranking in Vampire's `Kernel/Ordering.cpp:903-916`. Under
`vorder=2` the levels follow its numbering too: `Shell/SineUtils.cpp:48-142`
encodes predicate p, function f and sort s as 3p, 3f + 1 and 3s + 2 but decodes
the numbers by two, so predicate p has the level of the symbol numbered 2p, and
the bound when there is none. Every third predicate thus takes another
predicate's level and every third a function's. The predicates that naming and
general splitting introduce have the next numbers, so the first of them take
levels of input symbols too. Other lanes use the predicates' own levels, and
the bound for an introduced one.

The precedence is the engine's (`--fol-sp`, `--fol-spb`), which numbers
predicates and functions in one order; only the order within each kind
matters, and it is Vampire's when the scheme is: `--fol-sp=1` is
Vampire's default `frequency` (rare symbols greater, ties by first
occurrence), so a strategy without `sp` runs with `--fol-sp=1`.
`THVM_FOL_TRACE_GIVEN` prints the precedence first, smallest symbol
first, predicates and functions apart, as `name/arity:weight`: compare
it with Vampire's `--show_ordering on`.

The ordering table covers the whole label range through the last
Skolem symbol. Consecutive labels with equal boost and primary key
already have the tie order the comparator needs. The engine sorts a
single key per such run, then fills in its ranks in label order.
The result includes the exact ranks of unused labels and of symbols
removed by preprocessing.

A bitmap records which labels occur in the input or in the final
clauses. Only those rows of the symbol table need initialization.
Precedence jumps over gaps as one run, except when the boost can
change inside a reserved range. Knuth-Bendix weights visit the marked
labels in order. A precedence weight retains removed symbols in the
compact ranking, while an occurrence count uses the final clauses.

With `spb=5` (Vampire `intro`), generated symbols rank above the
input symbols. With `spb=4` (`non_intro`) the input symbols rank
higher. Both preserve the selected comparator within each group.
Occurrence order bypasses both boosts, following `Kernel/Ordering.cpp`.

The reader tracks symbols created by Vampire preprocessing, including
goal definitions and split predicates. The clausifier also recognizes
Skolem labels and the reserved naming range, including the equality
proxy. The ground goal transformation normally assigns its constants
minimal precedence. An explicit boost orders them with the other
generated symbols. Interpreted arithmetic keeps its separate ordering.
Helpers created by typed erasure can lose their origin before the
clausal reader sees them, so the strategy decoder marks these options
approximate. The proof fixture in `tests/atp/atp_inproc_spb.sh`
checks both orientations of a Skolem equation and goal definition folding.

`--fol-hyp-goal=0` (`THVM_FOL_HYP_GOAL=0`) reads TPTP `hypothesis` clauses
as Vampire does, as assumptions: they stay in the set of support but their
descendants are no goal clauses (`Kernel/Inference.hpp`, `isGoal`). A lane
asks for the same reading with `hyp_assume=1`, whatever the load was read
with. Goal guessing (`gtg`) runs after the reading in Vampire
(`Shell/Preprocess.cpp:128`) and over every unit, so a hypothesis it takes
for a goal stays a goal: on GRP177-1 the Twee transformation then names
the hypotheses' subterms as Vampire does, and the lane proves it in 180
activations (Vampire 187).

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
For 30 the selected negatives retain their clause order. Vampire
generation swaps each into the next selected position. Beyond the
64-bit mask, membership uses the same polarity test, including the
equality exception under reversed polarity.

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

10, 25 and 26 implement Vampire's complete selectors 2, 3 and 4
(`Kernel/BestLiteralSelector.hpp`). They use the comparator chains of
1002, 1003 and 1004. Selector 2 prefers larger literals. The other two
avoid positive equalities and prefer fewer top-level variables. Selector
3 then prefers fewer distinct variables. Selector 4 prefers fewer
variable occurrences and then larger literals. Lexicographic order
breaks ties. Equality comparisons put terms before variables and order
variables by number. Two compound sides retain their native order
because Vampire's term sharing IDs are unavailable.

The best negative literal wins unless every maximal literal outranks it.
Otherwise the maximal literals are selected. In Vampire generation order
a proper subset of several maximals moves to the front in quality order.
The entire clause keeps its original order when all literals are selected.
These selectors check maximality beyond the 64-bit eligibility cache on
demand. Run `bash tests/atp/atp_inproc_complete_selection.sh` with the
in-process solver and checker paths to exercise both polarities.

28 applies Vampire's complete selector 10 with the 1010 comparator
(`Kernel/LiteralSelector.cpp:99-115`, `Kernel/BestLiteralSelector.hpp:129-158`).
It ranks negative equalities first, then larger literals, negative
polarity and lexicographic order. A negative literal that beats even
one maximal literal is selected on its own. Otherwise all maximal
literals participate. In `r(f(a),f(a)) | ~q(a) | p(X)`, both positives
are maximal and `~q(a)` outranks `p(X)` on polarity, so 28 selects
`~q(a)`. The existing mode 9 falls back to the two maximals when the
highest ranked literal is positive. Decoded strategies and portfolio
lanes keep their previous selection. Use `select=28` in an explicit
lane or `--fol-select=28` to opt in.

27 is Vampire's selector 0 (`Kernel/LiteralSelector.cpp`,
`TotalLiteralSelector`). All ordinary literals stay eligible in input
order. Superposition still orients the equation's sides with the term
ordering. The native `--fol-select=0` keeps its maximal-literal fallback.
Total selection allows a proof by refutation but cannot certify
satisfiability through the saturation completeness check.

29 is Vampire's selector 1 (`Kernel/MaximalLiteralSelector.cpp`). In a
clause with negative literals it compares only those with each other and
selects the first that no other one exceeds, whatever the positive ones are.
In `r(X) | ~n(X,Y)` with `r` above `n` it selects `~n(X,Y)`, where 0 takes
`r(X)`. A clause of positive literals keeps all its maximal ones. It is a
complete selection. HWV104-1 needs it: with `r(X)` selected the
transitions chain into clauses of more than 30 literals.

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

The other inputs (the goal clauses) take the ordinary way, as in
`addInputClause`: forward simplification, then backward simplification
against everything kept, the active axioms included, then passive. The
VGEN entry pass (`cnf_vgen_entry`) gives them that turn under set of
support too and keeps the active axioms live while it runs; on GRP405-1
Vampire's entry 78 rewrites definition 11 with goal 12 before its first
given and proves the problem in 315 givens.

## Vampire's LPO

Under `to=lpo` the lanes compare with `thvm_lpo_vampire`
(`src/lpo/vampire.c`), Vampire's own algorithm (`Kernel/LPO.cpp:42-200`):
`clpo` with `cMA`, `cLMA`, `cAA` and `alpha`, and the one-way `lpo` with
`lexMAE` and `majo`, which stop at the first argument that decides and
keep no memo. `thvm_lpo` memoizes every pair it visits, and on the large
lattice terms of LAT086-1 the lookups cost ten times the walk: Vampire's
entry 77 took 5.6 s there for the 42 givens Vampire activates in 0.4 s,
and takes 0.5 s now. Both give the same answer under a total precedence
(a `LPO_VAMPIRE_SELFCHECK` build compares every call); equal precedences
of distinct symbols, recursion past 512 frames and the lane's deadline
go to `thvm_lpo`.

## Vampire's AVATAR: `THVM_FOL_VAVATAR`

`--fol-vavatar=1` (`THVM_FOL_VAVATAR=1`, with AVATAR on) makes the engine
split, name and choose branches as Vampire does with its defaults
`aac=ground`, `anc=known`, `amm=on`, `acc=off`, `sas=minisat`. Other
values are Vampire's options, `key=value` separated by `:`: `aac=none`,
`anc=none|known|all_dependent|all`, `amm=off`, `acc=on`, `alpa=true|false|none`, `add=on|off`.
A lane asks for them with `cfg:avatar=1,vavatar=1` and `aac_none`, `anc`, `amm_off`, `acc`, `alpa`, `cn`, `add`
(`tools/casc/vstrat.py` maps Vampire's strings).

- Names (`Saturation/Splitter.cpp`, `tryGetComponentNameOrAddNew` and
  `getComponents`): a split clause's components are named in descending
  order of their first literal, so the last literal's component first. A
  ground unit takes its atom's SAT variable, negated when the literal is
  negative; with `aac=ground` its complement is a component too, named by
  the opposite literal and stored before it. Any other component gets a
  fresh variable. A name outlives its clauses: a component derived again
  later gets the same name.
- Polarity advice (`Splitter.cpp:128-143,1182,1218`) sets MiniSat's saved
  phase when a component gets a new name. The lane values 0, 1 and 2
  mean none, true and false. True prefers the signed component, so a
  negative ground literal prefers a false variable. A non-ground
  component always has a positive name. With `aac=none`, naming the
  opposite ground literal later updates the phase of the same variable.
  An automatically created complement gives no second advice. Propagation
  and subsequent phase saving can override the suggestion. Random advice
  remains unsupported. See `tests/atp/atp_inproc_alpa.sh`.
- Single literals (`Splitter::conjectureSingleton`, `cn=on`, lane field
  `cn`): each literal of a component of more than one literal is named as a
  component of its own, before that component. A clause that does not split
  gives its literals too. No SAT clause asks for them: the saved phase makes
  the solver try them first, and the minimized model keeps such a component
  selected while it does not care about its variable. A refutation from one
  adds its negation, and the guess is gone. `p(X)` tried for `p(X) | r(X)`
  subsumes everything made from that clause, so a search that would go on
  for ever can end. See `tests/atp/atp_inproc_cn.sh`.
- SAT clauses (`doSplitting`, `handleNonSplittable`, `handleEmptyClause`):
  the split clause is the negated dependencies and the names, added again
  each time the clause is derived; a branch refutation is the negated
  dependencies; a non-splittable clause that is a known component (or,
  under `anc=all`, any clause) adds the negated dependencies and its name
  once. The component index hashes the variable-independent shape
  before copying a non-splittable clause. Only a populated bucket
  needs a canonical copy. The lookup returns a guard number, so its
  temporary terms can be reclaimed even if the clause enters the queue.
  `SATClause::removeDuplicateLiterals` sorts, dedupes and drops
  tautologies before the solver sees them.
- The solver (`src/vsat/`) is the MiniSat Vampire bundles
  (`Minisat/core/Solver.cc`, `mtl/Heap.h`, `mtl/Sort.h`) with Vampire's
  settings, under `SAT/MinimizingSolver.cpp`, stacked as
  `SplittingBranchSelector::init` stacks them. Fresh variables have
  activity 0, decide false by default, and leave MiniSat's heap in the order 1, n,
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
- Deletion (`Splitter.cpp:1543-1616`). With `add=1`, losing a selected
  guard retires its live component and conditional descendants, including
  clauses that depend on several guards. The Boolean name, saved component
  and proof citations survive. When the guard returns, the component gets
  a fresh clause number. Its children have to be derived again. The given
  trace reports `delete-deactivated` and `restore-component` with the
  zero-based guard. A run that deleted clauses cannot certify saturation.
  Without this option, inactive children are parked lazily. This approximates
  explicit `add=off`. Vampire's size-dependent `add=large` remains unsupported.
  See `tests/atp/atp_inproc_add.sh`.

- Congruence closure (`acc=on`; `SplittingBranchSelector::processDPConflicts`,
  `Saturation/Splitter.cpp:331-381`): every ground unit is named, even a
  non-splittable one (`shouldAddClauseForNonSplittable`, `:705-718`).
  After each satisfiable solve the model's literals that name ground units
  (`SAT2FO::collectAssignment`, don't cares left out) go to the port of
  `DP/SimpleCongruenceClosure.cpp` in `src/fol/scc.c`: curried terms, the
  constants TRUE and FALSE for predicate atoms, a proof forest per class.
  While it refutes them, `DP/ShortConflictMetaDP.cpp` keeps the cores at
  most one literal longer than the shortest (counting literals not fixed
  at level 0), each negated core becomes a SAT clause and a ground clause
  of the proof (`theory_tautology_sat_conflict`, citing
  `theory(equality)`), and the solver solves again. CheckProof confirms
  such a premise-free ground clause by congruence closure on its negated
  literals.
- Discount order: Vampire simplifies backward with the selected clause
  before it activates and splits it (`Saturation/Discount.cpp:30-41`,
  `SaturationAlgorithm.cpp:1097-1114`), and under its AVATAR a simplifier
  may hold assumptions the simplified clause lacks: the clause waits
  until they leave the model and the result holds both
  (`Splitter::onClauseReduction`, `:1314-1380`). The engine follows both
  under `THVM_FOL_VAVATAR`, at selection (`cnf_vgen_select`) and for new
  clauses (`cnf_consider`). In particular, if an active clause subsumes
  a new conclusion under extra assumptions, the conclusion keeps its
  original assumptions and proof and waits before its first selection.
  When those extra assumptions cease to hold, the conclusion returns
  to passive. An unconditional subsumer still discards it immediately.
  On SWV540-1.010 under Vampire's `acc=on`
  strategy the activations match Vampire's for 101 steps, and the run
  proves it in 493 activations (Vampire 366).

Under `THVM_FOL_TRACE_GIVEN` the engine also prints these events as
`[TG] split: deps -> names`, `[TG] proved: deps`,
`[TG] non-splittable: deps -> name` and `[TG] recomputeModel: +: ...`
and `-: ...`, in Vampire's names. Vampire prints its own with
`--show_splitting on`:

```
vampire --decode '<strategy>' --show_new on --show_active on --show_splitting on --proof_extra free -p off PROBLEM.p
```

The standalone in-process unit-equality lane `ueq-lpo-avatar` uses
Discount with LPO and reverse-frequency precedence, as in Vampire's
LAT391-1 run. It names nonsplittable clauses
(`anc=all`) at activation (`sac=on`) with preordered demodulation.
Run it with `bin/tptp_inproc --ueq-lane=ueq-lpo-avatar --wall=15 --proof PROBLEM.p`.
The `cfg:` syntax accepts `vorder=1` for matching comparisons with the same
passive container and generation order.

For an isolated clausal lane, add `s2a_formula=1` to its `cfg:` specification
to initialize the derivation-depth age queue with formula-level SInE ages.
The strategy decoder selects this mode for explicit Vampire `s2a=on`.
The level is the round in which SInE reaches the formula over the full input,
as in Vampire's `sine_to_age` (Shell/Preprocess.cpp and Shell/SineUtils.cpp).
Seed and symbol-free formulas start at age 0. Unreached formulas start at 255.
Preprocessed clauses inherit the age of their source when available. With no
formula records the lane computes levels over clauses. Set `s2at` for tolerance
(default 1, or -1 to admit every symbol as a trigger) and `s2agt` for the
generality threshold (default 0). The strategy decoder carries explicit
`s2at` and `s2agt` into lane specifications and C initializers.

Set `s2a_source=1` to compute formula levels without the unary sort tags,
fixed-point guards and theory axioms added by typed erasure. Only tag
functions identified by trusted erasure definitions qualify. Ordinary
equalities and symbols with similar names still count. Generated tag
definitions and theory axioms receive age 255. This affects the levels
used for input ages, split queues and predicate ordering. All clauses
remain available to search and proof output. Formula selection and
MePo continue to use their ordinary symbol sets. This option is off
by default and does not change the strategy decoder.

Set `s2a_naming=1` to give clauses introduced by subformula naming the
unreached level 255, following Vampire's premise-free naming definitions.
Clauses of the original formula keep its level. This applies when the lane
uses `s2a_formula=1` or a formula SInE split queue. The given-clause trace
reports the resulting `age` and `sine` on `[TP] final` inputs when used.

`tools/vampire_align/avatar_replay.py VAMPIRE_TRACE [aac=..] [anc=..] [amm=off] [alpa=..]`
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

### The queue after a change of model: `vav_queue`

With `avatar=1,vavatar=1,vorder=1,vav_queue=1` a change of the SAT model
goes through Vampire's unprocessed queue
(`Saturation/Splitter.cpp:1548-1720`, `cnf_vgen_model` in
`src/fol/vgen.c`):

1. Components leave with the clauses that depend on them. Under `add=2`
   (`add=large`) a clause heavier than each component it depends on is
   deleted, and derived again when it is needed. The others wait.
2. Clauses parked because of an assumption that no longer holds return.
3. New components enter, and with them the clauses that waited for them.

A returning clause takes a new number, meets forward simplification again
and then simplifies the others. So it joins the simplification indexes
behind the clauses that stayed, and a parked clause is in none of them. A
clause can wait for its activation more than once.

A simplification may use a premise with further assumptions that hold in
the current model. The simplified clause is then parked under them instead
of deleted. `vav_fsr=1` gives subsumption resolution the same right.
Clauses that went to the SAT solver, or that a limit retired, stay as
proof records and simplify nothing.

The order in which clauses leave and return is Vampire's as well. Each
assumption has the list of the clauses that were built under it, the ones
since simplified or split included (`CnfVgKids`,
`Splitter::assignClauseSplitSet`). When it leaves, the list is read from
the front and the last entry fills each gap. When it returns, the list
goes to the queue from its end.

- A clause that another one made redundant is gone from the list. A clause
  that split, or that evaluation changed as it entered the queue, stays in
  it, and comes back to split or to be evaluated again.
- An empty clause goes to the SAT solver as it enters the queue, not at the
  end of the round (`cnf_vgen_requeue_empty`).
- A clause that cannot be split goes to the SAT solver when it is selected.
  If its assumptions still hold, the component that names it must be in the
  search from then on, so it returns to the queue at once
  (`Splitter::handleNonSplittable`, `cnf_hand_over`). The clause handed over
  simplifies nothing any more. The engine's own AVATAR does the same: before,
  a component could be parked by a clause that then left, and SYN466-1 ended
  without an answer (`fol/avatar-unit-handed-to-its-component`).

`THVM_FOL_TRACE_GIVEN=1` prints `[TG] park:` for each clause that waits and
`[TG] back:` for each that returns. One difference is left: a clause that a
limit retired stays away, while Vampire keeps it in the lists.

Every replacement, forward or backward, goes to the end of the queue and
is checked for subsumption before its next rewrite. The rewritten literal
comes first in it (`Inferences/ForwardDemodulation.cpp:161-172`). A lane
without `vav_queue` keeps the literal's place.

A deleted clause does not block a saturation claim here: when its
component returns, its premises are activated again and derive it anew. A
model that Vampire's solver did not supply still blocks the claim.

## Superposition from variables

Vampire's `sfv=off` maps to `sfv_off=1`. Under ordered superposition,
the native and Vampire-order generators exclude a bare variable as
the source of a rewrite. In `X=c`, the side `c` is still available.
In `f(X)=X`, `f(X)` remains available. Equality factoring keeps its
own iterator. Lookahead consults the filtered active index while
estimating both sides of a candidate equation, following
`Kernel/LookaheadLiteralSelector.cpp` and `Kernel/EqHelper.cpp`.

The restriction can lose a refutation. For example, `X=c` makes every
element equal, so `p(a)` and `~p(b)` conflict. A restricted search
can exhaust its queue without deriving that conflict. The engine
remembers encountering equality even after a clause retires and
withholds the saturation claim in this mode. Equality-free inputs can
still receive a model verdict. See `tests/atp/atp_inproc_sfv.sh`.

## Vampire's generation order: `THVM_FOL_VGEN`

A single `cfg:` lane can change the generator independently of the queue.
`THVM_TPTP_LANE=cfg:sup=1,vgen=1` runs Vampire's generator with the
ordinary queue. With `vorder=1,vgen=0`, the queue follows Vampire and
the generator stays ordinary. An explicit zero or one overrides
`THVM_FOL_VGEN` for that lane. If omitted, the environment setting
applies when present, otherwise the lane follows `vorder`.
`tests/atp/test_atp_clausifier_reload.c` checks both directions and
restoration of equality handling across consecutive calls.

`--fol-vgen=1` (`THVM_FOL_VGEN=1`) runs the given clause's generating
inferences as Vampire 5.0.1 does (`src/fol/vgen.c`):

- Calculus. Generation ordinarily requires superposition with an
  ordering or an input without equality. Other lanes use the ordinary
  calculus to keep all needed paramodulations. Under `vorder=2` or
  `er=1`, `sup=0` keeps equality resolution and factoring with an ordering
  but omits superposition, as `sup=off` does in Vampire
  (`Saturation/SaturationAlgorithm.cpp:1436-1451`). Such a lane can only
  report a refutation (`cnf_vgen_entry`,
  `tests/atp/data/saturation/self_overlap.p`).

- Term ages. The registry assigns ids in construction order. Full pairs
  of 64-bit structural hashes live in pages of 2048 entries in that
  order. Each 32-bit index slot contains a one-based id and a fragment
  of the second hash. A match still requires both full hashes. Only a
  miss can trigger index growth. If allocation fails, existing ages
  remain available and a new term sorts last until insertion succeeds.
  A direct cache of 1024 recent keys checks the same full hash pairs.
  Substitution and rewriting pass the computed ages to equality
  normalization. Clause insertion registers the two sides left to
  right once, including variables, before comparing their ages.
  `fol/vgen-term-ages` checks collisions and stability across resizes.

- Entry. Vampire forward-simplifies its input clauses off a stack, the
  last one first (`SaturationAlgorithm::init`, `newClausesToUnprocessed`),
  so before the first given an input goes when an input after it subsumes
  it, and of two variants the earlier one goes; under Otter a retained
  input also subsumes stored ones backward when backward subsumption is on
  (`Otter::onClauseRetained`). Under Discount and `sos` nothing goes
  (`cnf_vgen_entry`).

- Numbers. A clause gets Vampire's number when it is built
  (`Kernel/Clause.cpp`), and the passive queues break their last tie by
  it, so equal keys activate in Vampire's order. A given's conclusions
  are numbered as its rules build them, and every clause a
  simplification builds takes the next number at that moment.
- Conclusion order. Vampire simplifies a given's conclusions only after
  building them all, the last one first (`SaturationAlgorithm::activate`
  and `newClausesToUnprocessed`,
  `Saturation/SaturationAlgorithm.cpp:805-836,1097-1172`). The engine
  does the same: the conclusions wait until the given's rules are done,
  packed off the heap so that the ones it then drops free their cells,
  and are simplified from the last one back. Under Otter and LRS a
  retained conclusion simplifies at once (`Saturation/Otter.cpp:46-69`),
  so this order decides which of two conclusions rewrites the other. On
  GRP718-1 the given `mult(i(X0),mult(X0,X1)) = X1` yields
  `ld(X1,X0) = mult(i(X1),X0)` and then `mult(i(unit),X0) = X0`. Taken
  first to last, the first rewrites the second to a tautology; taken
  last first, the second is retained and is Vampire's 16th given clause
  (`tests/atp/atp_inproc_conclusion_order.sh`).
- Term sharing. Applying a substitution reuses a constructor when
  all its arguments are unchanged. Each variable still receives its
  first-use number and every constructor registers its term age in
  the original order. The queue stores packed terms in blocks of
  4096 32-bit words. Each temporary constructor uses one word for its
  label and arity followed by its arguments. A variable uses one word.
  A subterm allocated before the activation keeps its full two-word
  handle. These immutable cells survive every rollback inside the
  activation. Block growth keeps earlier offsets valid without copying
  the whole batch. If a block allocation fails, packing restores the
  offset of the clause being written. The queue drains and forgets
  the boundary before the next collection. A forward
  rewrite can cite the original packed clause as a proof step when
  its literal count, signs and atoms still match the saved input.
  A changed or unavailable input is packed again. The proof record
  keeps a unit's sign inline and a wider clause's signs in the same
  blocks as its atoms. The original clause can then be released. To
  recover a retained chain the engine follows the links once to size
  the arrays and once to fill them from the end. It decodes the steps
  oldest first, aborting the lane if it cannot restore every step.
  `fol/vgen-packed-rewrite-chain` checks this on 80 mixed-width steps.
  A clause normalized in one turn grows its proof arrays geometrically,
  with no intermediate clause array for a single rewrite. Both paths
  attach the complete history before making the conclusion available.
  Failure to allocate or attach the history aborts that search.
- When Discount unpacks a conclusion or its earlier proof
  steps, it reuses constructors with the same label, arity and children
  (`Indexing/TermSharing.cpp`). Each lane caches up to 65,536 handles.
  The cache records at most 256 insertions per turn and skips further
  insertions so a discarded turn can clear every borrowed handle before
  the heap rolls back. A collection invalidates the entire cache. Cache
  misses allocate the usual constructors and leave term ages unchanged.
- Replaced conclusions. A conclusion that forward simplification
  replaces goes back to the end of Vampire's queue as its replacement
  (`SaturationAlgorithm::forwardSimplify`,
  `Saturation/SaturationAlgorithm.cpp:906-1036`) and is simplified again
  when its turn comes, after every conclusion retained meanwhile. The
  engine does the same, one rewrite a turn: the replacement takes the
  next number and the end of the queue, and only the last clause in the
  queue takes all its rewrites at once, since nothing could move before
  them. The backward replacements a retained clause makes take the same
  way, the last one built first. Under Otter and LRS a stored replacement
  simplifies backward in its own turn (`Saturation/Otter.cpp:64-69`).
  Under Discount the selected clause builds backward replacements before
  activation. Its generating conclusions therefore come off the stack
  first. The replacements still get their turns if a split skips generation.
  With Vampire's AVATAR and `sac=off`, a surviving replacement meets the
  splitter before entering passive, just like a generating conclusion
  (`SaturationAlgorithm.cpp:981-985`). With `sac=on` it waits for selection.
  They can simplify backward only when selected (`Saturation/Discount.cpp:25-41`).
  On COL006-5 under `ueq-vamp-cmin`, which runs
  without backward demodulation, the 15th given clause yields
  `apply(apply(apply(apply(s,s),X0),X2),X1) = ...` and, later, an
  instance of it with `strong_fixed_point` for `X0`, the replacement of
  a longer conclusion. Simplified at once the instance is stored before
  the general clause is retained and is the 16th given clause; on its
  second turn the general clause rewrites it to a tautology, as in
  Vampire (`tests/atp/atp_inproc_ueq_follow.sh` proves the problem by
  that lane).
- Forward demodulation. Vampire rewrites one term a step: the first,
  taking a term before its arguments and the last argument first, that
  a unit rewrites, at all its occurrences in that literal
  (`Inferences/ForwardDemodulation.cpp:90-215`). Of the units that
  rewrite the term, the first that its `DemodulationLHSIndex` returns
  and the ordering admits wins. That index is a term code tree
  (`Indexing/CodeTree.cpp`, `Indexing/TermCodeTree.cpp`), ported as
  `src/fol/ctree.c`: a left side compiles to its symbols in preorder, a
  new one hangs its first differing op at the end of an alternative
  chain, a chain of more than five symbol alternatives moves them into
  a search structure, and retrieval tries an op before its
  alternatives, the latest alternative first. So the unit that wins is
  neither the oldest nor the newest in general; on GRP729-1 the engine
  took the oldest of two units at given 137, where Vampire's tree
  returned the newer. A query flattens each literal argument once in
  preorder. The depth-first walk restarts the matcher at each subterm's
  offset in that array, using subtree sizes to find the next sibling.
  The walk still visits the last argument first. A failed instruction
  tries its own alternative at the same offset immediately. Only an
  instruction that succeeds needs to save its alternative for later.
  A repeated variable first compares subtree sizes, then checks the
  terms for equality. Each rule stores its
  variable numbers in order of first occurrence. Rules that differ by
  renaming share the same matching instructions, so a successful path
  uses the selected rule's numbers to turn the matched subterms into
  its substitution. Only slots touched by the previous match need
  clearing. The ordering and redundancy checks use this substitution
  directly. A rejected rule releases its temporary terms. The first
  accepted rule keeps its instantiated right side for the rewrite.
  See `fol/code-tree-immediate-alternative` and `fol/code-tree-bindings`
  in `tests/atp/test_fol.c`.
- Backward demodulation. The clauses a retained unit rewrites come in
  the order Vampire's `DemodulationSubtermIndex` returns instances of
  its left side (`Indexing/TermIndex.cpp:78-116`,
  `Inferences/BackwardDemodulation.cpp:60-200`), from a substitution
  tree (`src/fol/vtree.c`) whose variables are rigid for the query.
  The query only matches, so it binds without an occurs check, as
  Vampire's `FastInstancesIterator` does, and visits the same nodes: a
  query binding a function term enters only the child with that top,
  which each node keeps beside its term. The index names an instance
  by its place among the subterms of its literal; each literal's
  subterms are listed once and kept across queries until a collection
  moves the terms, though the instances of one literal come back
  apart. A leaf keeps its entries sorted by clause number past six, as
  Vampire's skip list does, so a removal finds its entry by that
  number. For each target the first admissible instance wins. The step
  rewrites all occurrences of that term in its literal and leaves other
  matches for later steps. Under Otter and LRS the index holds passive
  clauses too, and a retained clause enters after its own backward rewrites.
  Under Discount only active clauses enter. Parking or retiring a clause
  removes it, and a parked clause returning to passive waits for activation
  before it reenters (`tests/atp/test_fol.c`, `fol/vgen-discount-backward-demodulation`).
- Goal inheritance. A clause a simplification builds is derived from
  the goal when either premise is (`Inference::init2`,
  `Kernel/Inference.cpp:314-330`), so a goal unit that rewrites a
  clause makes the result a goal clause, which `nwc` then weighs
  without the non-goal factor. A queued clause keeps the goal bits of
  every unit that rewrote it in its earlier turns. On REL033-3 a
  rewrite by a goal unit at given 412 otherwise left a clause weighed
  as non-goal and selected later than in Vampire.
- Literal order. Activation reorders the given's literals as Vampire's
  selector leaves them, selected first; the given then enters the indices
  before its inferences run (`Saturation/SaturationAlgorithm.cpp`,
  `activate`), and a clause deleted meanwhile leaves them after. A clause
  leaves with the side comparisons it entered with: the path ordering
  calls every pair incomparable once its wall deadline has passed, and
  the entries to take out are the ones put in.
- Partners. Binary resolution, the superposition subterm index and its
  left-side index are Vampire's substitution trees (`src/fol/vtree.c`,
  `Indexing/SubstitutionTree*`), so partners come back in Vampire's order.
  A backward superposition hit gives a literal number and a subterm
  position. Resolve it in the list for the comparison recorded at
  activation, even if selection moved the literal. Backward demodulation
  uses the same cache with both sides and reads the list in reverse.
  The cache key includes the atom and the comparison. A garbage
  collection discards all the lists. `fol/vgen-indexed-subterms`
  checks positions in the three orientations and after invalidation.
  During insertion only a stored key can change. Each node holds its
  root cell directly. The walk carries the incoming term by cell id and
  stores indices into the argument array only for positions below the
  stored root. Cloning a shared cell can move the array. Repeatedly
  inserting the same key consumes no more argument slots.
  `fol/vtree-only-arguments-need-slots` also exercises a table full
  of constants with no argument array.
  An intermediate node keeps its first three children inline. The fourth
  moves them to a sorted array. A leaf uses the same space for its
  entry pointer, capacity and count of removed entries. A large sorted
  leaf marks a removed clause id vacant while retaining the search key.
  It compacts in order once half its slots are vacant or it needs space
  and can recover a quarter of the array. This avoids moving the same
  tail for every clause retired by one backward demodulation. Both
  retrieval modes skip vacant ids. `fol/vtree-retire-large-batches`
  checks the order through removals, reinsertion and leaf reuse.
  A recycled leaf can reuse its array until its role changes.
  The recovery tests inject allocation failures both
  on the first insert and at the transition to sorted children.
  A single child needs no backtracking point. The visitor follows these
  edges in a loop and rolls back their bindings together at the enclosing
  branch or query. For instance retrieval an unbound special variable
  can take the child term directly. In a sorted node all variable children
  precede the functions, so after trying the matching function only that
  prefix remains. `fol/vtree-instance-paths` checks both retrieval modes
  against a grid of terms, including a repeated variable and removals.
  Backward demodulation, resolution and superposition poll the deadline
  while consuming partners. The same check applies when processing
  their pending conclusions. A single given can rewrite thousands of
  passive clauses, so the next given can be too late to stop. If the
  deadline fires the lane aborts and releases its pending conclusions.
  `fol/bdem-deadline-inside-partner-scan` checks the substitution tree,
  ordinary index and linear scan paths.
  Keys and conclusions take any number of arguments. A key deeper than
  the trees take, and a conclusion deeper than the substitution walker
  follows, leave inferences out, and each one counts in `g_fol_loss.total`, so
  the run claims no saturation. If an allocation fails while building
  a literal or term key, the index stops before it can insert a partial
  key. A failed tree insertion disables further use of that tree pool.
  `tests/atp/test_atp_recover.c` injects a failure at each allocation
  in both insertion paths and checks cleanup and loss accounting.
- Rules and conclusions. The rules run in `CompositeGIE`'s order (binary
  resolution, factoring, forward then backward superposition, equality
  resolution, equality factoring); positions follow
  `EqHelper::getSubtermIterator` and `getSuperpositionLHSIterator`, the
  literals of a conclusion are laid out as each rule builds them, the
  variables numbered in order of first application (`RobSubstitution`),
  and an equation's sides are ordered as `TermSharing::argNormGt` orders
  them. Rebuilding an equation keeps its sort-specific predicate through
  argument swaps, substitution and rewriting. Equality factoring requires
  both equations to have the same predicate and uses it for the new
  disequality. Subsumption then matches an equation either way round, as
  Vampire's `MLMatcher` does.
- Literal maximality aftercheck. With `--fol-lma=1` (`THVM_FOL_LMA=1`),
  generation compares the instantiated pivot with the other selected
  literals in its premise. The check requires superposition, Vampire
  literal ordering, KBO or LPO and a Bachmair-Ganzinger complete main
  selector. Total selection and incomplete main selectors skip it.
  An axiom selected separately under set of support still follows the
  main selector's eligibility. An explicit lane setting `lma=0` overrides
  the environment. The default is off.
  A strictly greater competitor blocks the inference. Binary resolution
  also rejects ties with a selection-positive competitor on either side.
  Superposition compares target companions after simultaneous rewriting
  when enabled and rejects ties on the equality source only. Factoring,
  equality resolution and equality factoring admit ties. Factoring checks
  the removed literal even when it lies outside the selected prefix.
  The checks share the conclusion's variable map. See
  `tests/atp/test_fol.c` and `tests/atp/atp_inproc_lma.sh`.
- Selection. Vampire's Discount loop simplifies a selected clause before
  activating it (`Saturation/Discount.cpp`, `forwardSimplify`): forward
  subsumption and subsumption resolution first, then one demodulation
  step. Selection uses the same code tree and term order as forward
  demodulation during generation. With Vampire's AVATAR, selection
  can use a rule whose extra assumptions hold in the current model.
  The original then waits for that rule to become inactive. For
  example, with `f(X) = X`, one selection rewrites `p(f(a),f(b))` to
  `p(f(a),b)` and `p(f(a),f(a))` to `p(a,a)`. See
  `fol/vgen-discount-forward-demodulation` in `tests/atp/test_fol.c`.
  A clause replaced there goes back to passive through the
  unprocessed clauses, and that selection activates nothing; the engine
  follows this without AVATAR and under Vampire's AVATAR, and otherwise
  activates the replacement at once. A following lane with AVATAR on
  therefore runs Vampire's AVATAR (`vavatar`). Under the engine's own, on
  LAT076-1 a rewritten Twee definition came first at the 11th activation
  and the lane timed out; under Vampire's, the lane proves it in 507
  activations (Vampire 381). A new conclusion, too,
  meets subsumption before demodulation, so one an active clause subsumes
  is deleted unrewritten. Every simplifying inference, not demodulation
  alone, keeps its main premise's age (`Kernel/Inference.cpp`).

The `ueq-vamp-s2a` lane requests Vampire's partial redundancy check
with `prc=1`. An explicit clausal configuration can request it with
`cfg:vorder=1,prc=1`. The setting belongs to that lane. Setting
`THVM_FOL_PRC` explicitly overrides the lane, as does `--fol-prc`
for a direct clausal run. The check corresponds to Vampire's
`prc=on` (`Shell/PartialRedundancyHandler.cpp`). When a positive unit
resolves a literal away, or a unit equation rewrites a clause into a
smaller one, that instance of the clause is recorded, and later
resolutions and superpositions on an instance of it are skipped. The
side unit must have no AVATAR assumptions. A conditional unit can
justify a step on its branch, but the record contains no split
constraints and can outlive that branch. A conditional target may
still use an unconditional unit. The regression for both inferences
is `fol/vgen-partial-redundancy-guards` in `tests/atp/test_fol.c`.

A clause's first such record caches its distinct variables in Vampire's
hash table order. Selection orders the literals, then
`SortHelper::collectVariableSorts` visits each literal's arguments
right to left. The traversal and double hashing are shared with
function definition introduction. Applying the unifier in this order
also numbers unbound variables in the conclusion
(`ConstraintIndex::getInstances`). Omitting absent variables matters
on a sparse premise. See `fol/vgen-partial-redundancy-variables`.

The named lanes `ueq-v25-40` and `ueq-v25-41` enable this check in
Discount and Otter respectively. Both use inverse precedence weights.
Entry 40 separates its two SInE buckets. Entry 41 also stores clauses
in the higher bucket and uses preordered backward demodulation.

Comparing active unit equations up to variable renaming and exchanging
sides, this change extends the matching prefix on LAT076-1 from 236
to all 381 activations under the 2025 UEQ strategy 40. On strategy
41 the prefixes on LAT140-1 and LAT169-1 extend from 235 and 418 to
all 624 and 552 respectively. On COL049-1 strategy 22 matches all 202
activations, while strategy 17 still diverges at activation 55.

Five Vampire defaults the strategy strings leave implicit also shape the
trace. Vampire 5's symbol precedence is by frequency, rare symbols greatest
(`sp=frequency`, `--fol-sp=1`). It runs no backward demodulation unless
`bd` is set (`--fol-bd=2`), and no backward subsumption unless `bs` is
(`--fol-bs=0`). Its demodulation of a positive unit at the top of a side
is checked by encompassment (`drc=encompass`, `--fol-drc=1`): a clause of
more than one literal is always redundant, a unit when the redex is a
proper instance of the rule. `doe=on` (`--fol-doe=1`) demodulates
equational literals only. Both generation and Discount selection skip
predicate arguments before choosing a rule. In
`tests/atp/atp_inproc_doe.sh`, the earlier rule for `f(a)` matches only
the predicate of `p(f(a)) | g(h(a)) != g(a)`. The rule for `h(a)` must
still simplify the disequality, leaving `p(f(a))` after equality resolution.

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

### Extensionality resolution

`THVM_TPTP_LANE=cfg:vorder=1,er=1` enables the filtered rule from
`Inferences/ExtensionalityResolution.cpp:196-283` and
`Saturation/ExtensionalityClauseContainer.cpp:36-98`. The default
`focus-queue` pass enables it too. A positive variable equality
`X = Y` can resolve with a selected disequality even when the selector
chose another literal of the first clause.

```text
X = Y | C(X,Y)         s != t | D
---------------------------------
C(s,t) | D             C(t,s) | D
```

The two conclusions are separate inferences. The first premise must
contain at least two literals, exactly one positive equality of distinct
variables, and no other equality or disequality of that sort. The
disequality must have the same sort. Each premise gets a separate
variable namespace. The original set of support and split guards carry
through the ordinary two-parent resolution path.

`src/fol/extensionality.c` indexes both kinds of active premise by clause
number. A typed clause can be in both lists on different sorts. Activation
looks up only the opposite list and retirement unlinks both entries. The
index contains no terms that need relocation. The checker verifies the
printed resolution against its actual parents in both equality orders.
`tests/atp/atp_inproc_extensionality.sh` exercises both superposition
settings and rejects a proof with a changed residue.

### Unit-resulting resolution

Under this order a lane's `urr` runs Vampire's algorithm
(`Inferences/URResolution.cpp`, ported in `src/fol/urr.c`) as the first
generating rule. The literals of an active clause meet the active units
in substitution tree order, one literal at a time. Each level takes the
literal with the largest count of symbols minus distinct variables and
extends every partial result breadth first. One literal may stay unless
the mode is `ec_only`. A unit also visits each active clause with a
literal it resolves. Outside `urr=full`, an item with variables in at most
one literal takes only the first matching unit.

Conclusions are numbered as they are built and queued last first. The
steps before a conclusion are kept as retired binary resolutions for the
proof, so `urr=full` over many active axioms can fill the clause store
within one activation. The rule has no set-of-support filter of its own,
and the symmetric and tagged variants keep the engine's older rule.

### Following new guarded units

`THVM_FOL_VGEN_UNIT=1` adds a bounded resolution pass to the generation
order above. When classic AVATAR changes its Boolean assignment, a
fresh predicate unit can lose its chance to meet an active partner.
After the generation iterators release their snapshots, the pass tries
new guarded resolution units against older, unguarded partners from the
resolution index. A complementary unit can close the branch. A ground
positive unit can yield a ground equality from a binary clause. Both
cases retain the original split assumptions and enter ordinary clause
processing. The pass is limited to 1,024 visits and eight conclusions
per activation and excludes its own output.

The pass requires Discount, indexed binary resolution and classic AVATAR.
It is an optional search extension. `tests/atp/atp_inproc_thf_order.sh`
compares disabled and absent settings and checks both conflict paths
with combined passive and generation ordering on `NUM636^1`.

## What still separates the traces

The first divergence of each traced problem, and the Vampire mechanism
behind it, is the list of what trace-level parity still needs:

- AVATAR without `vav_queue`, past what `THVM_FOL_VAVATAR` ports: names follow the engine's
  literal order, which differs from Vampire's in generated clauses
  (SYO678-1); clauses split or registered at activation (`sac=on`,
  `anc=all`) come in another order once the passive queues differ
  (LAT083-1, an extra registration before Vampire's tenth); and Vampire
  never activates a refuted branch's complement component (LAT030-1, `b =
  join(...) <- (1)`, most likely rewritten to a tautology when selected),
  while the engine activates a partly rewritten copy and spends its search
  under it.
- Forward subsumption resolution without `vav_queue`. When several literals
  can be cut, Vampire takes the one its clause code tree meets first; the
  engine takes the first in its own index order.
- Inputs with a trivial literal (`t = t`, `t != t`, a repeated one). The
  engine drops it before it counts the symbols, which can change the
  precedence.
- The order the input clauses meet AVATAR when it splits at insertion
  (`sac` off), without `split_entry`. Vampire splits them as they leave
  its unprocessed queue; the engine splits them as they are inserted, in
  clause number order.
- The order of the clauses of a formula, in a lane without `cnf=4` or
  `cnf=5`. The engine's own clausifiers list them in another order than
  Vampire's, which changes the clause numbers and with them the ties of the
  passive queues.
- Under `THVM_FOL_VGEN`, what the engine still approximates:
  - Term ages. `TermSharing::argNormGt` orders two non-variable sides by
    the age of their shared terms; the engine keeps a registry of the
    terms it has built, in its own order, so a disequality between two
    fresh terms can come out reversed (BOO020-1). A term built by
    applying a substitution or a rewrite gets its registry key from its
    arguments' keys, so each new node is hashed once.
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
