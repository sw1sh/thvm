# Finite model building

`bin/FindProof` answers `Satisfiable` (no conjecture) or `CounterSatisfiable`
(a conjecture that does not follow) with a finite model, found by a SAT-based
model builder in the style of MACE and Paradox and checked against the
problem before it is printed. The method is Claessen and Sorensson, "New
Techniques that Improve MACE-style Finite Model Finding" (CADE-19 workshop on
model computation, 2003); Vampire's builder is Reger, Suda and Voronkov,
"Finding Finite Models in Multi-Sorted First-Order Logic" (SAT 2016).

The code is `tools/atp_cli/fmb.c` (it reads the front end's globals: the
records, the symbol table, the rename table) over the CDCL (conflict-driven
clause learning) solver of `src/cdcl/`. Its tests are `bin/test_cdcl`
(`tests/atp/test_cdcl.c`) and `bin/test_atp_fmb` (`tests/atp/test_atp_fmb.c`,
problems in `tests/atp/data/fmb/`).

## The solver

`src/cdcl/` follows MiniSat (Een and Sorensson, SAT 2003) with Glucose's
literal block distance (LBD): two watched literals with a blocking literal per
watch, first-UIP (unique implication point) conflict analysis with recursive
clause minimization, VSIDS (variable state independent decaying sum) over a
binary heap, phase saving, Luby restarts (unit 100 conflicts), and a cleanup
that deletes half of the learnt clauses, the glue clauses (LBD at most 2) and
the reasons kept, worst LBD and lowest activity first, compacting the clause
arena when a quarter of it is dead. It solves under assumptions and takes
clauses between solves, so one instance grows across the domain sizes. A poll
callback (the deadline), a conflict budget and an arena limit stop a solve with
an unknown verdict.

## The encoding

The builder reads the problem's records as parsed (`g_oe_form`: universally
closed, the conjecture negated) and clausifies them again for grounding:

1. **Binders apart.** The parser keys variables by name within a record, so
   `![X]: (p(X) | ?[X]: q(X))` binds one id twice and dropping the quantifiers
   would merge the two `X`. Every binder gets a fresh id first.
2. **Miniscoping.** Quantifiers are pushed inward: `!x` over a conjunction and
   `?x` over a disjunction distribute, and the parts of the other connective
   that do not mention `x` leave its scope. A Skolem function or a Tseitin
   name then takes only the variables its subformula needs; without this a
   NLP (natural language processing) conjecture names its conjunction over 15
   variables, `n^15` cells.
3. **Clausification** by the front end's own Skolemization, distribution and
   Tseitin routine (`src/fol/cnf.c`). Its Skolem and Tseitin counters are
   restored afterwards, and a heap, wall or label stop (or a problem past
   20000 clauses) falls back to the front end's clauses.
4. **Flattening.** Each literal becomes `p(x1..xk)`, `f(x1..xk) = y` or
   `x = y` over variables: a non-variable subterm `t` is replaced by a fresh
   variable `z` and the literal `t != z` joins the clause (identical subterms
   share `z`), and a negative `x != y` is removed by substituting `y` for `x`.
   `$true` and `$false` take their values; tautologies drop.
5. **Clause splitting.** A flat clause with `v` variables has `n^v` ground
   instances. Variables are eliminated one at a time, the one whose
   literals mention the fewest variables first (the min-degree order of
   variable elimination): the literals that contain `x` leave the clause
   as their own clause `A | q(S)`, and the rest keeps `~q(S)`, where `q` is
   a fresh predicate over the variables `S` the two parts share. The
   remainder no longer mentions `x`, so a chain of nested definitions
   (a deep term flattens to one variable per subterm) narrows to a few
   variables per clause; each part `A` is eliminated the same way. When no
   elimination narrows the clause, the remainder takes the cheapest
   two-part split by `4^v1 + 4^v2` against `4^v`, if any. SWW913+1's
   13-literal conjecture clause flattens to 223 variables: one-split-per-
   level recursion left 58 of them in one clause, elimination leaves 17.
6. **Grounding** over the domain `{1..n}`: one SAT variable per predicate cell
   `p(e1..ek)` and per function cell value `f(e1..ek) = d`; every flat clause
   instance; functionality (`f(e..) != d | f(e..) != d'` for `d < d'`); and
   totality (`f(e..) = 1 | ... | f(e..) = n`) guarded by an assumption literal
   of the size.

Sizes run `n = 1, 2, ...` in one solver. Going from `n - 1` to `n` adds the
cells, instances and functionality clauses that mention element `n`, and a
totality clause per cell under the new size's assumption; the old size's
assumption is then fixed false, which retires its totality clauses while the
learnt clauses stay. An unsatisfiable answer without assumptions means no size
from `n` up has a model, and the builder stops.

**Symmetry breaking** is Paradox's least-number heuristic over the constants
(Skolem constants included), in order of first occurrence: constant `c_i`
takes a value at most `i`, and `c_i = d > 1` only if some earlier constant is
`d - 1` (the second constraint for the first `4n + 8` constants). Any model
can be renumbered to satisfy both, so no size loses a model.

**The budget.** Before a size is built, its new ground literals and cells are
counted from the flat clauses (`n^v - (n-1)^v` instances each) and the
signature; past 40 million ground literals or 4 million cells across the run,
or past size 64, the builder stops without a verdict instead of exhausting
memory. The solver's clause arena is capped at 800 MB. The search polls its
deadline every 256 conflicts and 1024 decisions, the grounding every 65536
instances.

## Soundness

A model is claimed only after every original record evaluates true in it:
quantifiers range over the domain, and each symbol is read from the found
tables (a symbol the clauses lost reads as the first element or false). The
check is independent of the encoding: renaming, miniscoping, clausification,
flattening, splitting, grounding and the solver can only lose a model, never
make the claim of a false one. The evaluator searches a block of like
quantifiers over a conjunction (`?`) or a disjunction (`!`) by backtracking,
each part tested as soon as the block variables it mentions are bound, so a
conjecture binding 12 variables over 40 conjuncts costs a few hundred
bindings instead of `6^12`; formulas past 4000 levels take an explicit-stack
evaluator, and a record that needs more than 400 million evaluation steps is
not read, which refuses the claim.

The claim keeps every refusal of the one-element claim (`fof_one_elt_claim`,
[casc_strategy.md](casc_strategy.md) section 3.2): numbers and distinct
objects, `$`-symbols, a name at two arities or as both predicate and function,
a quoted atom aliasing a plain name, records the scanner does not read, roles
outside the axiom and conjecture family. Typed input (TF0, erased to FOF by
Input from `tff_erase.c` for monotyped non-arithmetic TF0/TX0 under tag
erasure is equisatisfiable ([typed_first_order.md](typed_first_order.md)), so
the builder runs on it and reports `Satisfiable` or `CounterSatisfiable` once
every erased record evaluates true (omitting the untyped `FiniteModel` block).
Arithmetic (TFA, `g_cli_tfa`), polymorphic (TF1, `g_cli_tf1`), higher-order
(THF, `g_cli_thf`), and native sort-indexed equality (`g_te_native_neq != 0`)
inputs are refused. Pure-polarity predicates (occurring only positively or only
negatively in the input formulas) are fixed to constant true or constant false
with zero SAT cells regardless of arity, and non-pure symbols are supported up
to arity `FMB_MAX_ARITY = 32`.
`g_cli_tfa`), polymorphic (TF1, `g_cli_tf1`) and higher-order input (TH0,
encoded in TF0, `g_cli_thf`) are refused on their own count as well: number
sorts are infinite in every model, a model of the TF1 translation need not be
a TF1 model, and a first-order model of the encoding is no Henkin model.
These refusals are checked before the builder runs, so a refused problem
costs nothing (the `fmb` lane gives up at once).

The library-wide check, on TPTP 10.0.0 with the CASC entry on one core at
30 s (`THVM_ATP_SCHED_MAX_PAR=1`, the `fmb` lane second in the sequence): on
1172 problems whose status is Theorem or Unsatisfiable (720 CNF, 150 of them
unit equality, and 452 FOF, a stratified sample) it never answered
Satisfiable or CounterSatisfiable, and neither did the builder alone given
the whole 30 s on the same problems (1164 gave up, 8 ran to the wall). Nor
did either claim a model on 206 problems whose translation the claim refuses
(100 TH0, 100 TFA and the 6 TF1 problems of the library whose status is
Satisfiable or CounterSatisfiable). The 1371 models it claimed on the
Satisfiable and CounterSatisfiable problems below went to two independent
checkers: `tools/casc/model_check.py` verified 1327 and reached no verdict
within 120 s on the other 44; Vampire 5.0.1's `--mode model_check` accepted
1356 at its default limit and 6 of the other 15 at a 1200 s limit. Neither
rejected a model; on 9 (NLP Satisfiable problems with large predicate
tables) neither reached a verdict.

## Measured

On one core at 30 s, over the 1953 problems of TPTP 10.0.0 rated below 1
whose status is Satisfiable (CNF) or CounterSatisfiable (FOF), the CASC entry
answers 1371 where it answered 367 without the builder, losing none: CNF 217
to 825 (unit equality 0 to 148), FOF 150 to 546. The gains are spread over 37
domains, NLP (natural language processing) 312, SYN 124, LCL 117 and GRP 88
the largest. On the 60 FNT and SAT problems of the baseline sample at 120 s
on one core, FNT goes from 7 to 18 and SAT from 7 to 24 of 30 each, where
Vampire 5.0.1 has 20 and 23 and E 3.2.5 18 and 20.

## Output

`% SZS status Satisfiable` or `CounterSatisfiable`, then the FiniteModel block
in Vampire 5.0.1's form: a `tff` declaration per element `'fmb_$i_1'` to
`'fmb_$i_n'`, the `finite_domain` axiom, the `distinct_domain` axiom (for
`n > 1`), then one definition per symbol in Vampire's order (constants,
functions, propositions, predicates), each function and predicate as a
conjunction over its whole table, every symbol in the problem's own spelling
(the unquoting and long-name stand-ins mapped back). Exit 0 makes it a
schedule's winner.

## Where it runs

The builder runs as the `fmb` lane (`--fmb-slice=2`): the builder alone over
the lane's wall, on any input (unit equality included, which it clausifies
like the rest), then a give-up. It must not take the proof search's wall, and
most models it finds are small and quick: on a 150-problem sample of the
library's Satisfiable and CounterSatisfiable problems, 104 of the 109 it
solved took under half a second. So it gets a short slot of its own, early:

* **Many cores** (`THVM_ATP_SCHED_MAX_PAR` above 1, the default 5 and the
  competition's core count): `run_schedule` launches it first, with a tenth
  of the wall between 1 and 15 seconds (`fmb_slot_sec`), beside the first
  proof lanes; when it ends, its slot goes to the next lane, so on a theorem
  it costs one slot for at most that long and delays no lane. It runs once.
* **One core** (`THVM_ATP_SCHED_MAX_PAR=1`, [casc_strategy.md](casc_strategy.md)
  section 3.3): second in both fitted lists, 6 s at a 120 s wall (2 s at
  30 s), placed by hand.

A direct run (no `--schedule`) runs no builder; `--lane=fmb` or
`--fmb-slice=2` runs it alone. `THVM_ATP_FMB=0` drops the slot from the
concurrent order and makes the lane give up at once
([env_knobs.md](env_knobs.md)).

## What it does not do yet

* Sort inference (Paradox's, or Vampire's multi-sorted builder): one domain
  for every sort, so a problem whose sorts need different sizes needs the
  largest everywhere.
* Function cells in the symmetry breaking beyond the constants.
* A Tseitin name or Skolem function past arity 16 (wide conjectures the
  miniscoping does not narrow) stops the builder.
