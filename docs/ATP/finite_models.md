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
binary heap, phase saving and Luby restarts (unit 100 conflicts). It solves
under assumptions and takes clauses between solves, so one instance grows
across the domain sizes. A poll callback (the deadline), a conflict budget and
an arena limit stop a solve with an unknown verdict.

A solve that lasts over 1000 conflicts (`CDCL_FIRST_CONFLICTS`) goes on with
the algorithms of Kissat and CaDiCaL (Biere, Faller, Fazekas, Fleury, Froleyks
and Pollitt, "CaDiCaL 2.0", CAV 2024), written anew here; neither solver is
linked, and [bench/sat](../../bench/sat/README.md) runs them beside ours.

* **Two modes in turns**, each for about as much propagation as the other. The
  focused mode decides the variable bumped last (a linked list, move to front)
  and restarts as soon as the LBDs of the last 33 or so conflicts are a tenth
  worse than their long average. The stable mode decides by VSIDS, restarts by
  reluctant doubling (unit 1024) and takes the values of the longest trail
  that had no conflict; from time to time all values are reset to the best
  such trail's, to true or to false, or to what local search finds.
* **Local search** (`src/cdcl/walk.c`), ProbSAT as in Kissat: from the values
  the decisions would take, variables of clauses not satisfied are flipped at
  random, the fewer clauses a flip breaks the likelier. The assignment with
  the fewest such clauses gives the values to go on with.
* **Restarts keep** the first decisions that would be taken again.
* **The cleanup** goes by tiers: the LBDs under which half and nine tenths of
  the uses of learnt clauses fall. Clauses of the first tier stay while they
  are used, those of the second if they were used lately; of the rest the ones
  with the highest LBD go, half of them at first and up to nine tenths later.
* **A learnt clause is shortened** past minimization (`src/cdcl/shrink.c`):
  where one assignment of a level implies the clause's literals of that level,
  it takes their place (Fleury and Biere, SAT 2021).
* **A new learnt clause** removes those of the last four that it subsumes.
* **Vivification** (`src/cdcl/vivify.c`), every few thousand conflicts for a
  tenth of the propagation: the negations of a clause's literals are asserted
  one after the other, without the clause; a conflict or an implied literal
  shows which of them it needs.
* **Propagation** reads a binary clause off its watch, and looks for a new
  watch where the last search in the clause ended.

**Preprocessing** (`src/cdcl/simp.c`). A solve still open after 4096
conflicts (`CDCL_PLAIN`) starts again on preprocessed clauses, as Vampire's
builder solves every size with MiniSat's `SimpSolver` (Een and Biere, SAT
2005). Subsumed clauses go; a clause another one subsumes but for one
opposite literal loses that literal; and a variable is replaced by the
resolvents of its clauses when these are not more and none has over 20
literals. After CaDiCaL and Kissat, a variable that the clauses define as a
conjunction is resolved on its definition alone. Both also let the resolvents
be more by up to 16; on the sets of `bench/sat` that decided no more and made
the search on a pigeonhole argument about three times as long, so it is left
out.

Two more steps come before the elimination, both from Kissat:

* **Congruence closure** (`src/cdcl/congruence.c`; Biere, Fazekas, Fleury and
  Froleyks, SAT 2024). Two variables defined as the same conjunction are one,
  and so are two that a pair of binary clauses makes equal; merging them can
  make further definitions the same. Two copies of a circuit fall together
  this way without a search, which is what HWV065-1 asks.
* **Bounded variable addition** (`src/cdcl/factor.c`; Manthey, Heule and Biere,
  HVC 2012). Where each of k literals stands before each of n clause rests, a
  new variable turns the k * n clauses into k + n. The pairwise exclusions of
  a pigeonhole argument shrink to chains, which is what SYN914-1 asks. The
  elimination leaves these variables alone.

What is left goes to a solver of its own. The model extends over
the eliminated variables in reverse order. Every clause made names those it
follows from, mostly the two it resolves, and the solver keeps the antecedents
of what it learns (`CdclLog`), so `cdcl_core` (`src/cdcl/core.c`) reads the
clauses and the assumptions a refutation rests on. Clause sets over 4 million
literals are solved as they are.

Set `THVM_FMB_CDCL_CHRONO=1` to enable chronological backtracking in the
uniform and multi-sorted searches. A backjump over more than 100 levels
above the assumptions undoes one level and keeps the lower-level
assignments. With `THVM_FMB_TRACE=1`, the solver reports its cumulative
decision count and chronological jumps.

`THVM_FMB_CDCL_REUSE=1` preserves live assumptions on scheduled restarts
of a solve's first 1000 conflicts and reuses the initial decisions whose
activity exceeds the best unassigned variable's activity. A tie ends the prefix. The solver examines at most
4096 heap entries and decision levels combined before resuming search.
All assignments above the root are still released on exit. With tracing
and an explicit value of 0 or 1, each solve reports cumulative restarts,
prefix hits, levels retained, scan limits, decisions and propagations.
This switch affects only the native model builder.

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
4. **Function elimination.** On small untyped unit equations the builder
   unfolds definitions before it names ground terms. See below for the
   reconstruction of the original signature.
5. **Flattening.** For untyped unit equalities, first name each compound
   ground side and its compound subterms from the leaves up, following
   Vampire's `FMB/DefinitionIntroduction.hpp` (lines 61-151). For instance,
   `f(g(a),g(a)) != b` gives `d1 = g(a)`, `d2 = f(d1,d1)`, and `d2 != b`.
   The ordered tuple of function and argument symbols identifies a definition
   across clauses. The private constants take part in symmetry breaking and
   stay out of the exported model. After 4096 names any further new terms
   use ordinary flattening. Each literal becomes `p(x1..xk)`, `f(x1..xk) = y` or
   `x = y` over variables: a non-variable subterm `t` is replaced by a fresh
   variable `z` and the literal `t != z` joins the clause (identical subterms
   share `z`), and a negative `x != y` is removed by substituting `y` for `x`.
   `$true` and `$false` take their values; tautologies drop.
6. **Clause splitting.** A flat clause with `v` variables has `n^v` ground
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
7. **Grounding** over the domain `{1..n}`: one SAT variable per predicate cell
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

When the input is monotone (no positive equation with a naked variable;
see **Monotonicity** below), a size the solver does not decide within
30000 conflicts (`FMB_SIZE_CONFLICTS`) is passed by: its assumption stays
open and the next size is built. A model of a monotone input extends to
every larger size, so passing a size loses no model, and a refuted size
closes every open size below it. Climbing one refuted size at
a time stalls where the refutations are hard: the HWV state-machine
problems (HWV039_10 to HWV051_20) name 201 state constants that must
collapse into a few elements, and with the symmetry breaking numbering
them against their state chain (see **Symmetry breaking**) every size
below the model's was a hard refutation; the search stopped at size 8
after 30 s.
When the ground budget stops the climb, the sizes passed by are revisited,
smallest first, each with a budget doubling from 60000 conflicts
(`fmb_revisit`; half the time left while the multi-sorted search still has
vectors, and whatever that search leaves), and the model is read from the
tables of the largest size built. A slice the wall stops during the
revisits resumes them. The instances of the larger elements do not block a
smaller size's model: by monotonicity they are satisfiable beside it.
Stopping the climb earlier, once the ground set has grown 8, 16 or 32
times since the first size passed by, was measured too: it speeds up
LCL255-1 (model at size 5, the ground set growing 18 times by size 7) but
cuts off the HWV models at sizes past 20, and solved 129 to 130 of 211
satisfiable problems Vampire solves at 15 s, against 135 without it, at
30 s (121 before sizes were passed by).

A non-monotone input passes no size by. Its larger sizes may have no model
(GEO078-4 and SWW435-1 have models of sizes 6 and 3 that need more than the
budget, and passing them lost both), and a revisited size would meet the
instances of the larger elements, which nothing guards. Revisiting in step
with the climb, at equal or a quarter of its conflicts, was measured too:
the revisits spent themselves on the hard refutations and solved fewer.

**Symmetry breaking** is Paradox's least-number heuristic over the constants
(Skolem constants included): constant `c_i` takes a value at most `i`, and
`c_i = d > 1` only if some earlier constant is `d - 1` (the second
constraint for the first `4n + 8` constants). Any model can be renumbered
to satisfy both, so no size loses a model. The constants are numbered as
Vampire numbers its signature (`fmbsso=occurrence`): typed input's as
declared, untyped input's as the text first names them, Skolem constants
last (`fmb_const_order`). The order decides how fast a model is found. The
HWV state-machine problems declare their states `constB0` to `constB200`
along `nextState` and list their clock facts from `constB200` down:
numbered as the text names them, HWV044_10 had no model at 15 s; numbered
as declared, the multi-sorted search refutes sizes 1 to 11 and finds the
model at 12 in 0.05 s (Vampire 0.2 s). Untyped input has no
declarations, so its constants on chains of ground binary facts `p(c, d)`
(no constant with two successors or two predecessors under `p`) come
first, breadth first along the facts from each constant no fact enters
(`fmb_fact_order`): HWV042+2 lists its clock and `nextState` facts from
`constB200` down, and numbered as named the climb stopped at 11 elements;
from `constB0` on it claims the model at 16 after 21 conflicts. Facts that
branch keep the text order: ordered along them, the KRS status constants
slowed KRS198+1's model from 1.6 s to 3.0 s, and 16 KRS problems the
portfolio decides in 2 to 11 s timed out. Each
sort the inference below finds numbers its constants on its own, in the
single-sorted climb as in the multi-sorted search (`fmb_const_chain`): a
model permuted within each sort stays a model of the flat clauses.
Numbered as one sequence, the three bit indices of HWV042-2 cut into its
chain of states, and the climb took 2.5 s to refute sizes 1 to 15 and
claim 16; numbered apart, 0.03 s.
The extension of the order to unary function cells (with at most 32
constants) assumes one permutation of the whole domain, so it is left out
when the constants span two sorts.

On an isolated `fmb:cells=all` lane the uniform search also orders
off-diagonal binary cells. After each diagonal entry `f(a,a)` it visits
`f(b,a)` and `f(a,b)` for each `b < a`. The order is independent of
the current size and stops after 128 cells including the constants.
For a result `d` at least two above the largest argument, some earlier
cell must have value `d-1`. To see why a model can be renumbered this
way, assign numbers to new values in order of first use. When an argument
needs a number, take the next free number. Any new number above the
largest argument must already have been used as a result or be the next
free one. The restriction therefore keeps a representative under domain
permutations at every size.

The distinction matters for lattices. Idempotence fixes the diagonal,
while off-diagonal entries can introduce elements. The regression
`tests/atp/atp_inproc_fmb_lattice.sh` enumerates the original assignments
on both returned tables for LAT101-1 and LAT122-1 and corrupts a meet
value as a negative control. It also checks a model for LAT111-1 after
reusing a decision prefix at a restart. The ordinary setting keeps the
original diagonal order.

The model writer keeps ground rows for tables with fewer than 4,096
tuples. For larger functions and predicates it compares all slices along
each argument, holding the others fixed. When the result never changes,
the writer universally quantifies that argument in the table definition.
Every omitted argument has its own variable. A binary-valued domain and a
12-argument operation that returns its third argument need just two rows
to specify all 4,096 values. This affects the printed model only.

The standalone C regression checker `tests/atp/check_fmb_ueq.c` reads a
unit-equality CNF problem and the solver's printed `FiniteModel` block.
It checks the domain closure, distinct elements and every table row in
the order FindProof prints them. It checks each binder and expands the
quantified columns before evaluating each source clause on
all assignments, including clauses from whole-file includes under
`TPTP`. It reads up to 64 MiB per problem file and 256 MiB per model.
For example, the ten-argument tuple operation in the four-element model
of NLP024-10 has 1,048,576 input tuples. The checker uses no solver code.
`tests/atp/atp_inproc_fmb_compact.sh` exercises both kinds of table and
checks rejection of a repeated binder, a repeated argument variable, a
missing row and a wrong result.

**The budget.** Before a size is built, its new ground literals and cells are
counted from the flat clauses (`n^v - (n-1)^v` instances each) and the
signature. An equation `X = Y` in a clause satisfies the instances that give
both one value: where q variables are equated pairwise, as in "at most q - 1
successors", `n(n-1)...(n-q+1)` choices for them count, not `n^q`, and the
grounder does not visit the others; past 40 million ground literals or 4
million cells across the run, or past size 64, the builder stops without a
verdict instead of exhausting memory. The solver's clause arena is capped at
800 MB. The search checks its deadline every 256 conflicts, every 1024
decisions and after 65536 visits to trail entries and their watched clauses.
The last check happens between watch lists so a long propagation can stop even
before a decision. A resumed solve finishes pending root implications and
reapplies its assumptions. Grounding checks the deadline every 65536 instances.

## Defined operations

The builder reuses `vpp_fde_all_record` in `tools/atp_cli/vampire_pp.c`,
following Vampire's `Shell/Preprocess.cpp` (lines 308-312). A definition
such as `d(X,Y) = f(Y,g(X))` lets the grounder replace `d(a,b)` by
`f(b,g(a))` and omit the table for `d` from the Boolean search. The
preprocessor orders definitions by their dependencies and keeps a
defining equation in the search when needed to break a cycle.

This pass requires one unit equation or disequation per original record
and the builder's own clausification. It skips inputs above 600 clauses
or 8192 term nodes. It returns to ordinary flattening if an unfolded
definition exceeds 128 nodes or the resulting clauses exceed 65536 nodes.
The limits count repeated occurrences.

Like Vampire's `FMB/FiniteModelMultiSorted.cpp` (lines 1145 onward),
the builder restores the eliminated functions before exporting a model.
It records the source equation and orientation so a paused search can
release temporary terms. For each tuple it binds the variables in the
defining side's argument order and evaluates the other side using the
tables already restored. The cell and evaluation budgets apply here too.
The evaluator still checks every original record. The tests in
`tests/atp/atp_inproc_fmb_elimination.sh` and
`tests/atp/atp_inproc_fmb_probe.sh` independently read the exported
tables, including after a pause.

## Conditional equations

The Horn-to-unit encoding in `tools/atp_cli/ifeq10.c` represents an
implication by a projection law `q(X,X,Y,Z) = Y` and an equation
`q(a,b,c,d) = d`. In an untyped unit-equality problem, either orientation
of the projection law with three distinct variables can identify a
conditional. The builder replaces the second equation by
`a != b | c = d` and peels nested guards from the conclusion in the same
way. It recognizes up to 16 conditional symbols by their laws alone.

If `a = b`, the projection law forces `c = d`. Conversely, a model of
the guarded clauses extends to the original signature by setting
`q(a,b,c,d)` to `c` when `a = b` and to `d` otherwise. This removes
the four-argument function from the Boolean search. Any remaining use
of a candidate as an ordinary function causes the builder to flatten
the original clauses again without this transformation.

The builder materializes each conditional's full table before checking
the original records and exporting the model. The same cell budget bounds
these extra tables. `tests/atp/atp_inproc_fmb_conditionals.sh` exercises
two nested conditionals, a forced contradiction, unrestricted uses and
a weaker law with repeated variables.

## Quasigroup witnesses

The `quasigroup` lane recognizes cancellation laws such as
`x*(x\y) = y` and `(y*x)/x = y` in either orientation, together with
an optional identity. The shared operation in the two pairs is the
product. An identity law also identifies the product when just one
division is present. The lane requires a single ground disequality.
It reads the operation symbols from the equations.

The search in `tools/atp_cli/fmb_quasigroup.c` constructs a group on
pairs modulo m and k by trying multipliers r satisfying `r^k = 1 mod m`.
It multiplies pairs by

```
(a,i)(b,j) = (a + r^i b, i+j).
```

For odd group orders it tries the involutive product `x*y = x y^-1 x`.
With an identity in the input it tries the Chein loop on two copies of
the group, written x and x'. Products without a prime use the original
group operation. The other three products are

```
x*y' = (y x)'     x'*y = (x y^-1)'     x'*y' = y^-1 x.
```

Each candidate product must be a Latin square. For every cell
`x*y = z` the solver sets `x\z = y` and `z/y = x`. It evaluates the
laws, searches for an assignment separating the two ground terms, then
passes all tables to the original-record checker. An unsuccessful search
falls through to the rest of the portfolio. It yields no refutation.

The search gets 0.015 of the wall capped at 0.35 seconds. If it finds a
witness, original-record validation may use up to 0.12 of the wall
capped at 1.5 seconds from the start of the probe. The standalone
`bin/tptp_inproc --ueq-lane=quasigroup --proof FILE` gets the whole wall.
`tests/atp/atp_inproc_quasigroup.sh` checks the resulting tables with
`tests/atp/check_fmb_ueq.c`, including a damaged interpretation and a
refutation following an unsuccessful search.

### A benchmark status discrepancy

The input GRP749-1 in TPTP v10.0.0 is labelled Unsatisfiable. Its seven
clauses admit a model from the group construction with `m = 7`, `k = 3`
and `r = 2`. Take the involutive product above. Left division is the
product itself. Right division is unique since the second coordinate
determines the unknown second coordinate and the remaining coefficient
of the unknown first coordinate is one of 2, 3 or 5 modulo 7.

Idempotence and left distributivity give both positive laws in addition
to the four division equations. With `a = (0,1)`, `b = (1,0)` and
`c = (0,0)`, the sides of the negative literal evaluate to `(4,1)`
and `(6,1)`. The independent checker validates 20,287 instances on
this model. Count it as a checked countermodel and report the label
disagreement separately from refutations. The input asks for the
converse of the implication proved in
[Kinyon and Phillips, A note on trimedial quasigroups](https://ibn.idsi.md/sites/default/files/imag_file/65-66_A%20note%20on%20trimedial%20quasigroups.pdf).

### Solving for a factor set

When a unit is present, `tools/atp_cli/fmb_extension.c` also searches
extensions of small abelian groups. A point has a quotient coordinate
x and a vector a over the field of two or three elements. The product is

```
(x,a) * (y,b) = (x+y, R(y)a + b + f(x,y)).
```

Here R is a right action by invertible linear maps. The search tries
the identity action, cyclic unipotent maps and pairs of commuting shears.
The factor set f is an unknown vector for each pair of nonzero quotient
coordinates. Setting both axes to zero makes (0,0) the identity.
Solving the product for its left or right argument gives the two divisions.
In the odd case R is the identity, and a square root has quotient
coordinate x/2 and vector coordinate `(a - f(x/2,x/2))/2`.

For each assignment in the quotient, the search evaluates the two sides
and works backwards through the expression tape one output coordinate at
a time. Each product adds the coefficient of its factor-set cell and
passes the transpose of R to the first argument. A quotient mismatch
or a nonzero coefficient on an independent input coordinate rules out
a universal law. The remaining conditions are homogeneous linear
equations in the unknown cells.

The search reduces these rows by Gaussian elimination. A goal with a
different quotient value or a free input coefficient already separates
with f zero. Otherwise the solver seeks a goal row outside the span
of the laws. It sets that reduced row to one, solves for the remaining
coordinates by back substitution, and constructs the entire product
table. The ordinary division and input checks run on the result.
`tests/atp/test_atp_fmb.c` compares the packed rows and extracted
solutions with exhaustive assignments for all triples of three-coordinate
rows over both fields.

## Self-distributive actions

The `action` lane in `tools/atp_cli/fmb_action.c` looks for a finite
counterexample when the positive equations include idempotence and
left or right self-distributivity. There must be a single binary operation,
at most 24 positive equations using only variables, and one ground
disequality. Each equation can name up to four variables or constants.
The lane preserves the order of the arguments. For right distributivity
it reverses every product and transposes the successful table back.

Write `x*y` for the left self-distributive operation. The lane enumerates
bases with at most four elements. Each row is a permutation fixing its
diagonal entry. The search checks `x*(y*z) = (x*y)*(x*z)` for every
triple of base elements. It then tries to extend the base by up to six
more points. Each base element x acts on these points by a map Lx. For
an outside point z and any element w, set `z*w = z`. The only nontrivial
mixed instances of the law are

```
Lx(Ly(z)) = L(x*y)(Lx(z)).
```

As soon as both inner images are known, one outer image forces the
other. A conflict rejects that branch. One point generates the extension,
so naming new images in order of first use avoids permutations of the
other points. The empty extension also competes. The search increases
the total domain size within this family, tests assignments to the goal constants and
checks the other laws for each candidate that separates the two terms.

The search also constructs affine bases on the integers modulo b,
for b from two through ten and every multiplier q. The product
`x*y = x + q(y-x)` is idempotent and left self-distributive. One extension
splits zero into two points. Project each argument to the base, multiply
there, and retain the extra point when the right argument was the extra
point and the result projects to zero. A split can invalidate a law, so
the search checks the whole extension.

When the affine rows and columns are permutations, the search first
constructs cyclic actions on up to four additional points, with at most
ten elements in total. Translation by a constant is an automorphism of
the affine base. It cyclically permutes the rows of an action while
leaving the extra points in place. The search keeps the lexicographically
least rotation. It also tries an action on one or two points together
with a second copy of that action. For outside points p and r, write p' for the corresponding
copy. Each base element acts on both copies by the same map. For a base
element x and arbitrary w, the rest of the table is

```
p*x  = p'       p'*w = w
p*r  = p        p*r' = h(p)'
```

The search enumerates maps h commuting with each base action. This
condition follows by distributing x over `p*r'`. The copied rows let
an outside point change a base argument while its copy fixes that
argument. The two extensions are generated from the law and the base.
Neither needs a stored operation table.

The general model checker evaluates the original records before printing
a finite model. Exhausting these restricted families says nothing about
unsatisfiability. The default probe uses at most 0.008 of the wall and
at most 0.25 seconds, before the general model finder. Run just this search
with `bin/tptp_inproc --ueq-lane=action --proof FILE`.
`tests/atp/atp_inproc_action.sh` independently checks both orientations,
the emitted tables and the fallback to a checked refutation.

## Finite lattice witnesses

The shared unit-equality portfolio recognizes a pair of binary operations
by the two absorption equations. It accepts both orientations and either
argument order for this test. The names of the operations, the problem
name and the stated problem status play no role. The `lattice` lane in
`tools/atp_cli/fmb_lattice.c` looks for a finite model of at most 24
positive identities and one ground disequality. It accepts up to four
variables per identity, four constants in the goal and 64 binary
operations per equation after common subexpressions are shared.

The search builds a finite order from bottom to top in increasing sizes
through eleven elements. Each element has a bit mask of its predecessors.
When inserting a new element, the intersection of its strict predecessors
with the lower set of each old element must have a greatest element.
This element is their meet. The intersection test also forces the mask to
be downward closed. Adding a greatest element last ensures joins exist.
The first common upper bound in this linear extension is the join.

The search orders predecessor masks and breaks ties between elements
with identical lower and upper sets. Three more reductions use the fact
that it suffices to find a smallest countermodel.

- The constants in the disequality generate the whole lattice in a
  smallest witness. Otherwise their sublattice is a smaller witness. An
  element with at most one lower cover and at most one upper cover
  cannot be obtained as a nontrivial join or meet. The search assigns
  each such element to a different constant before trying the rest.
- An interior element comparable with every element is a cut. Collapsing
  either side onto the cut gives homomorphisms to two smaller lattices.
  At least one preserves the disequality, and both preserve the identities.
- For a separating assignment, try identifying each join-irreducible
  element with its unique lower cover. Propagate each merge through both
  binary operations until the classes form a congruence or the goal
  values coincide. If the values stay apart, the quotient would be a
  smaller witness to the same identities.

For surviving candidates the search checks each remaining identity on
every assignment. It first retries the last tuple that violated that law
on an earlier table. Domain sizes only increase. It passes the resulting
tables to `fmb_claim_tables` for evaluation of the original records and
printing. Only this last check can produce a satisfiable answer. Search
exhaustion, a deadline or an unsupported shape leaves the problem open
for the rest of the portfolio. The isolation command is
`bin/tptp_inproc --ueq-lane=lattice --proof FILE`.
`tests/atp/atp_inproc_lattice.sh` checks the exported tables and verifies
a refutation after an unsuccessful lattice search.

### Searching larger orders

When enumeration through eleven elements finishes without a witness,
`tools/atp_cli/fmb_lattice_sat.c` tries a sixteen-element lattice. Each
unordered pair has two single-valued rows for meet and join. The literal
for `meet(a,b) = a` represents `a <= b`. The encoding requires a partial
order, equates this literal with `join(a,b) = b`, and requires greatest
lower and least upper bounds. It gives the goal constants distinct,
pairwise incomparable values and numbers the remaining goal subterms by
first use. The antichain restriction is a heuristic and can miss models.

Initially the solver encodes only the ground disequality and the lattice
structure. It evaluates the extra identities on a candidate table. On a
failure it fixes the proper subterm values in the antecedent of a clause
and requires the final operation to return the opposite side's value.
For an idempotent final application, the already fixed values suffice to
exclude the assignment. A batch learns at most 32 clauses, preferring
assignments that also constrain a new table cell. Each subsequent solve
retains these clauses. The bounded search allows 512 candidates and a
48 MiB solver limit.

For unit-equational input, the opening probe can leave a partially
searched order for the main finite-model slot. The solver retains its
table variables, learned clauses and round count. Time spent resuming it
comes out of the same slot. A different winner, exhaustion or the end of
the slot releases the state. Every candidate must still pass evaluation
on the original input. Failure to find a table never proves an identity.

### Ortholattices

When the two operations also have laws of the form `meet(x,c(x)) = low`
and `join(x,c(x)) = high`, the lattice probe tries ortholattices of
sizes 16, 20 and 24. It accepts both argument orders and reads the
bound constants and unary symbol from the laws. It may also use the
dual interpretation. As with ordinary lattices, this is a search for
a witness. Failure cannot establish a theorem.

Domain elements come in adjacent pairs, with 0 the bottom and 1 the
top. Complement toggles the low bit. The solver stores only the meet
table. A join entry is the complement of the meet of the two complements.
Equating `meet(a,b) = a` with `join(a,b) = b` enforces reversal of the
order. Unit clauses force the meet of a complementary pair to be zero.
The rest of the greatest lower bound constraints are shared with the
ordinary order encoding.

The goal constants name distinct pairs, and the first occurrence of
each new pair in the goal names its even side. Additional laws are
checked over the decoded tables. A failing assignment constrains only
the meet cells used by that evaluation. Before publication the solver
restores the join, complement and both constants and checks all original
input records. The test in `tests/atp/atp_inproc_ortholattice.sh`
reverses the operations, checks an extra universal identity and refuses
a model missing the complement.

## Multi-sorted search

One domain for every symbol makes a problem pay for its largest sort
everywhere, and climbing to that size means refuting every smaller one. The
KRS status problems (KRS177+1 to KRS271+1) name 19 status constants that
must be distinct, so the single-sorted search had to show that 19 constants
do not fit in 12 elements (a pigeonhole refutation) before trying 19. The
multi-sorted search (Reger, Suda and Voronkov, SAT 2016) runs after size 2
is refuted:

* **Sorts.** The argument and value positions (slots) of the symbols that
  one variable of a flat clause occupies, or that an equation `x = y` joins,
  fall into one sort (union-find over slots and variables). A model whose
  sorts all have size `N` is a model of size `N` of the clauses.
* **Monotonicity** (Claessen, Lilliestrom and Smallbone, CADE 2011): a sort
  is monotonic when no positive equation of the flat clauses has a naked
  variable of it, one no `f(..) != x` of its clause defines. Copying an
  element of a monotonic sort keeps a model a model, so it may be smaller
  than the domain; every other sort takes the largest size. The equations
  are read before splitting (`fmb_note_peq`), since splitting can move the
  defining literal into the other part.
* **Bounds.** A sort no function of arity one or more returns needs no more
  elements than its constants. When no positive equation of the sort exists
  at all, giving each constant an element of its own keeps a model, so such
  a sort is fixed at its constant count, constant `i` at element `i`.
* **Search.** Each size vector is grounded into a fresh solver, the
  totality and symmetry clauses of sort `s` under an assumption `m_s`. An
  unsatisfiable answer's failed assumptions name the sorts that must grow:
  a model with a larger sort outside that core, restricted to the current
  sizes, falsifies only that sort's totality, and a model with a smaller
  monotonic sort in the core grows into one at the current sizes. So no
  vector agreeing on those terms has a model (a nogood), and only the
  core's sorts grow. Vectors are taken smallest first by the sum of the
  sizes of the sorts not fixed (Vampire's order), then by ground literals
  (20 million at most); a solve past 2000 conflicts
  (`FMB_MS_CONFLICTS`) grows every sort, and its vector is tried again with
  four times the budget once twice as much other work is done (`fmb_ms_due`). The
  sizes that have a model are rarely the hard ones: LCL941_3 has one that
  takes 977 conflicts, behind three vectors that took 5 s at a first budget
  of 20000. A first budget of 1000 without the second try passed over the
  model of LCL965_15 (1041 conflicts).
  Ordered by ground literals alone, KRS206+1 grew a cheap sort to 90 elements
  before its model at sizes 19, 6 and 3.
* **Growth** (`fmb_ms_grow`). After a refutation within 100 conflicts
  (`FMB_MS_JUMP_CONFLICTS`) a monotonic sort of the core grows by a quarter
  instead of one (from 4 elements up): a model at a size passed over
  extends to the larger one. HWV049_1 and HWV049_3 refute every size
  below their models at 62 in a few conflicts each. Grounding the sizes one
  apart took the builder 2.1 to 2.3 s where one sort grows (HWV049_1,
  HWV049_3) and found no model in 15 s where two do (HWV049_2, HWV049_4);
  they now take 0.5 and 3.4 to 3.7 s (Vampire's portfolio starts them at
  77 elements, `fmbss=77`, and takes 3.8 to 7.5 s). Growing every sort of
  the core at once found HWV049_4 in 0.7 s but overshot on ITP310_10, whose
  cores name many of its 31 sorts, into a vector that took 5.8 s to solve.
* **Chain** (`fmb_ms_widen`). When both sorts are behind every refutation,
  the queue takes every pair of sizes with a smaller sum first: 209 vectors
  before HWV049_2's model at 63 and 3. So a third of the work goes to one
  chain of vectors, from the first one on, in which all sizes of a core grow
  at once. Its refutations exclude everything below them, and with the
  monotonic sorts a model at larger sizes is as good. HWV049_2 takes 1.5 s
  instead of 5.8. The chain ends at a vector it cannot decide within the
  budget. The search by declared sorts has none: there, on ITP386_10, it
  only added vectors that cost more to ground. With the chain and the smaller
  first budget the builder keeps all 111 of 300 satisfiable training problems
  it solves in 10 s.
* **Claim.** The model is spread over one domain of the largest size, a
  smaller sort reading its last element for the elements past its size,
  and checked like any other.

The early call gets half of the builder's remaining slot (at most 8 s) when a
sort is fixed, else 15% (at most 1 s; 45% and 5 s for typed input). The
search state stays: a resumed slot gives it the same share first when a
sort is fixed, and the rest of the space is searched when the single-sorted
search reaches its budget. The in-process portfolio
(`tools/atp_cli/tptp_portfolio.c`) gives the multi-sorted search a
slot of its own at once, for `min(6, 0.2 * wall)` seconds, when the first
slot ends with vectors left and a sort fixed at a constant count past the
size the single-sorted search reached (`fmb_ms_promising`: the KRS status
sort takes 19 elements with the climb at 9). The single-sorted search
waits for its next slot where it stopped (`fmb_resume_ms`).

If the wall interrupts construction of a single domain, its table may
be only partly filled. Each sort vector starts with a fresh solver, so
a live queue of vectors can still run. The builder records the last
complete size and enters `FMB_RESUME_SORTS`. It can resume the queue
across further interruptions. It never uses the partial domain to solve
or verify a model. Exhausting the queue releases both searches.

An earlier schedule gave any fixed sort a slot of `min(6, 0.2 * wall)`,
half of it for the single-sorted search. Of 6,263 FOF, FNT, MIX, SAT and
EPR problems, 550 qualified after the first slot. Of those, 487 were
theorems or unsatisfiable. Only KRS problems yielded models in this
slot. On a second run the size test kept every KRS problem and dropped
365 of the 465 theorems and unsatisfiable problems that qualified
under the earlier test.

The portfolio's late slot after the clausal lanes (three quarters of the time
they leave, 0.12 of the wall) is skipped
when the climb refuted every size up to 9 (`FMB_DEEP_N`) and past the
input's constant count, on input that is not monotone, with no
multi-sorted vector left (`fmb_deep`).
Splitting cuts the ground set of the LAT lattice identities about 9 times
(4.1 million literals at size 9 against 35.8 million), so the first slot
refutes sizes 1 to 11 where it used to stop on the ground budget at 9, and
the late slot spent 4 to 4.5 s of a 15 s wall on one or two more sizes,
time the unit-equality lanes after it need to prove them (LAT194-1 to
LAT214-1, BOO020-1, HEN011-3). Over 1,146 problems of every category
traced at 15 s, the late slot claimed 10 models, each after a climb that
had refuted at most size 6; the test skips 17 slots (58 s), all on
theorems and unsatisfiable problems. The constant count keeps an input
whose constants may need more elements than the climb reached.

On the 211 FNT, SAT and TFN problems Vampire 5.0.1 solves and the in-process
portfolio did not at 15 s, the builder alone at 30 s goes from 66 to 121:
the 49 KRS problems at size 19 (median 1.1 s), HWV049_3 at 62 (Vampire tried
77 first), ITP385_1, LAT109-1, SWW863+1, SWW901+1 and SWW921+1. The
in-process portfolio at 15 s goes from 41 to 100 of them. Passing
undecided sizes takes the builder alone to 135: 16 HWV models at sizes 14
to 25, which took it 10 to 28 s. Numbering the constants as declared
brings them to 0.1 to 0.8 s: of the 32 TFN problems Vampire solves and
the portfolio did not at 15 s, the builder alone at 15 s solves 26
(7 before).

In-process, typed input without a conjecture (TF0, Satisfiable or
Unsatisfiable) gives the builder `min(14, 0.42 * wall)` after the first
proof lanes. On the 337 TF0 problems of the library without a conjecture
at 15 s, 0.20 of the wall solved 123, 0.45 solved 125 (HWV120_10 and
HWV121_10, no refutation lost), and the builder first, at 0.45, solved
124. The one-core CLI list for typed input (`SEQ_TFF`) already gives the
`fmb` lane 48 s of 120. A second search with a size for each declared sort
(`as=group`) follows for 0.13 of the wall (ITP386_10 takes it 1.3 s), 0.07
with a conjecture. Slots of 0.30 and 0.12 with a conjecture lose 8 of 311
typed theorems at 15 s, found late by the clausal lanes, and win 2.

Half of these models take under 0.06 s, which the proof lanes ahead of the
builder used to turn into 3.6 s. The builder now opens with
`min(0.06, 0.004 * wall)` seconds. Without a conjecture a short clausal
refutation (at most 0.12 s) and a second slot of `min(0.4, 0.027 * wall)`
follow. With a conjecture most inputs are theorems, so there is only the
first slot. The grounding carries over to the later slots, and resuming
typed input returns to the multi-sorted search, which the first slot often
cuts off. At 15 s the 113 TF0 problems with a model in the CASC selection
take 85 s in all instead of 340 s, with the same answers, and 55 typed
theorems take 69 s instead of 66 s. `tests/atp/atp_inproc_tf0_models.sh`
checks the order, the resumed grounding and a theorem.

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
bindings instead of `6^12`. A block's truth depends only on the values of
its free variables, so the evaluator keeps it per binding of them (up to
ten free variables, a million entries per model): a nest of quantifiers
each over the last one's variable, the shape of a modal translation, costs
work linear in its depth instead of the domain size to the depth. A chain
of one connective (the parser nests a conjunction of k parts k deep) is
read left to right on an explicit stack, and the builder's own
miniscoping takes it apart the same way. Each quantifier variable of a
record tries first the value its Skolem term takes in the found tables:
the builder's clausification (`fmb_clausify`) is told, through the hooks
`g_fol_sk_note` and `g_fol_rect_note` of `src/fol/cnf.c`, which variable
each Skolem term replaced and which binders the rectification renamed,
and keeps the term's arguments as the record's variable ids.
That changes the order of the search, never its verdict: a QBF in FOF
(HWV071+1, 17 alternating blocks over 450 variables) is then read along
one binding per value of its universals instead of searched. Formulas
past 4000 levels take an explicit-stack evaluator.

For each record, `fmb_eval_original` first tries the original quantifier
order. After about a million evaluation steps it tries an equivalent form
with binders renamed apart, in negation normal form and miniscoped
(`fmb_eval_mini`). Miniscoping moves a quantifier inside the smallest
part of a formula that needs its variable. In SWW912+1, the nineteen parts
of `SEP_CLAUSES` can then be checked separately. Even on a two-element
domain the original order spends over 400 million steps on that record.

If both short attempts run out of work, each order gets the rest of its
own 400 million step budget, shared across the records of this model.
Each attempt begins with fresh variable bindings. The first complete
evaluation decides the record. A false record or one that neither order
can finish rules out a model claim. The unit clauses of PUZ015-3 can
require `3^14` bindings each.
The verification also stops at the lane deadline. It polls while walking
formulas and terms, and checks again before accepting the model. When
a later slice is available, a timed-out uniform check retries from the
same SAT assignment. A stopped revisit keeps its size open and a
stopped multi-sorted check requeues its vector. Each retry starts original
record verification over and still needs time to verify every record.
Negation normal form copies both sides of an equivalence, so nested
equivalences double at each level (SYN007+1.014 nests 27, 402 million
atoms in normal form): a record whose normal form would pass a million
nodes (`FMB_NNF_MAX`) is neither clausified again, the builder keeping
the input's clauses, nor read miniscoped.

The claim keeps every refusal of the one-element claim (`fof_one_elt_claim`,
[casc_strategy.md](casc_strategy.md) section 3.2): numbers and distinct
objects, `$`-symbols, a name at two arities or as both predicate and function,
a quoted atom aliasing a plain name, records the scanner does not read, roles
outside the axiom and conjecture family. For monomorphic non-arithmetic
TF0/TX0, tag erasure is equisatisfiable
([typed_first_order.md](typed_first_order.md)). The builder reports
`Satisfiable` or `CounterSatisfiable` after evaluating all erased records
and omits the untyped `FiniteModel` block.

The builder declines arithmetic (TFA, `g_cli_tfa`), polymorphic (TF1,
`g_cli_tf1`), higher-order (THF, `g_cli_thf`) and native sort-indexed
equality (`g_te_native_neq != 0`) before search. Number sorts are infinite.
A model of the TF1 translation need not be a TF1 model, and a first-order
model of the THF encoding need not be a Henkin model. A separate
[typed model search](higher_order.md#direct-finite-interpretations)
evaluates monomorphic THF directly before translation.

A predicate occurring with one polarity throughout the input gets a
constant truth value that satisfies every occurrence. It costs zero SAT
cells regardless of arity. Other predicates can have up to
`FMB_MAX_ARITY = 64` arguments.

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

In the single-process unit-equality portfolio, `fmb-small` starts the
uniform search before the first refutation lane on inputs with up to 600
clauses. It gets 0.001 of the wall, capped at 20 milliseconds. Before each
new size, the builder estimates the cumulative number of ground literals
plus table cells. Above 65536 it saves the current solver and waits for
the main `fmb` slot. The probe also has one budget of 256 conflicts across
all sizes. If the solver reaches it during a size, the main slot resumes
with the same totality assumption and learned clauses. The size stays open
even on nonmonotone inputs. No refutation follows from a budget pause.
The test in `tests/atp/test_atp_fmb.c` forces the last conflict to learn
a clause, then resumes to a model without repeating the conflict.

If the probe refuted size two,
the main slot first tries the deferred multi-sorted search. An interruption
during grounding requires a fresh uniform solver. Independent sort
vectors can still run. Changing the input clauses requires a fresh solver.
If every original record is already a universally closed unit equality or
disequality, changing naming or equality resolution has no effect. In that
case the solver retains its state across the intervening proof lanes.
A named lane runs alone. `tests/atp/atp_inproc_fmb_probe.sh` checks both
the early answer and the sequence of sizes across a pause.

On untyped first-order and clausal inputs with up to 2,000 clauses, the
default in-process portfolio also starts with the small-domain probe.
A one-element model or a direct proof can finish before this point. If
the probe fails, the portfolio tries to refute the loaded clauses.
Only a refutation can end this phase.

The opening model search has a budget of `min(3.5, 0.06 * wall)`
seconds. Four proof attempts use up to 10%, 7.5%, 4% and 4.5% of
that budget each. The first uses `epr-n10` on effectively propositional
input or `vamp-lrg` otherwise. The next three use the first three
competition strategies in `TPTP_VCASC_LANES`.

For [first-order premise selection](casc_strategy.md#first-order-premise-selection),
the solver inserts several probes after the second attempt. It gives
`focus-near` 6% and `focus-neg` 5%. Below 512 clauses, `focus-arity`
gets 4.5%. At 512 clauses or more, `focus-age` and `focus-inc` get
4.5% and 4%. Each probe has its own queue. If the probes fail, the
model search resumes with its saved grounding and gets back the time
spent on proof search, subject to the original overall deadline.
`tests/atp/atp_inproc_fof_probe.sh` checks an early proof, an early model,
and a larger model reached by resuming the same grounding.

For [clausal search](casc_strategy.md#clausal-search), the solver
can follow the four standard probes with `cnf-age`, `cnf-positive`,
`cnf-reverse`, `cnf-ext`, `cnf-ground` and `cnf-target`. They
get at most 3.6%, 4.5%, 4.5%, 4.7%, 11.2% and 22% of the opening
budget respectively. Clause count determines which ones run.

With at most 64 clauses the solver can restart an unfinished uniform
grounding of size two through eight. For Horn clauses without equality
and with unresolved sizes it tries the current size afresh, then its
successor if the current size was at least four. For non-Horn clauses
with equality and other predicates, it can return to size two when
the uniform search has already refuted sizes through four. A restart
changes the assignment order and receives at most 8.3% of the wall
or 2.5 seconds, whichever is smaller. A pending verification or
sort search always takes precedence. The same model checker applies
to every successful assignment.

In the process-based schedule the builder runs as the `fmb` lane
(`--fmb-slice=2`). It has the lane's wall time to clausify the input and
look for a model, including on unit equalities. It must not take the proof search's wall, and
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
`--fmb-slice=2` runs it alone.

The strategy decoder `tools/casc/vstrat.py spec` emits `fmb` for the
ordinary finite-model lane. Explicit options follow the colon in
`fmb:ss=3,as=function,cnf=3,nm=2`. Each field is optional. The clausal
initializer command rejects model lanes.

An explicit `nm` or `newcnf` in the strategy selects the same input pass
as in clausal search. The builder flattens those clauses directly, skipping
its own miniscoping and fixed-threshold clausification. The `cnf` field
selects Plaisted-Greenbaum (1), naming (2) or NewCNF (3). A threshold alone
selects naming. The `nm` field accepts zero or 2 through 32767, with 8 for
an explicit clausifier alone. The model still has to satisfy the original
records. Trace output reports the number of front-end clauses flattened.

The model options `erd=off` and `updr=off` preserve input equality guards
and unused predicate definitions, respectively. Both flatten the front-end
clauses directly. The original model checks still apply.

An explicit `sr` maps Vampire's symmetry ratio to tenths from 0.1 to 4.0.
For each inferred sort, at most the first `floor(sr * size)` constants
receive the earlier-value constraint, subject to the existing bounds.
When that prefix grows, the uniform solver adds constraints for all prior
values of newly admitted constants. The multi-sorted search computes
the prefix for each sort at its own size. Fixed sorts retain their fixed
values. The ordinary setting keeps the original bounds.

The isolated `as=function` setting uses one carrier size. On monomorphic
first-order input (TF0), the builder maps every variable, constant and
function result of a potentially nonmonotone sort through a fresh unary
function. The image of each function gives that sort's nonempty domain.
This works even when the image functions are not idempotent. The builder
evaluates the projected records and suppresses untyped model output for
typed problems. This implements part of Vampire's `fmbas=function`, with
the local conservative sort analysis. On untyped input only the common
size policy applies. The option excludes arithmetic, polymorphism,
higher-order input and explicit sort guards.

The `as=group` setting searches typed input by its declared sorts, as
Vampire's `fmbas=group` does. Sort erasure wraps the variables of a sort
`s` that is not monotonic as `tag_s(X)`, with `tag_s(f(..)) = f(..)` for
every function into `s`. The builder reads each tag as the identity
(`fmb_untag`), so an equation of two variables stays one instead of taking
four. Each tagged sort has a size of its own and all monotonic sorts share
one; an inferred sort takes the size of its declared sort or its bound,
whichever is less. The vectors of these sizes are searched as above, but
with no sort fixed, the cheapest to ground first whatever the sum of its
sizes, with a first budget of 20000 conflicts, since an undecided vector
brings a neighbor for each of up to 41 sizes (ITP382_10), and with every size dropped from a core that the refutation can do
without (`fmb_ms_shrink`). The single-sorted climb is left out: one size for all
sorts may never be a model (a sort of two elements beside one of three). In
the spread model `tag_s` maps every element past the sort to its last,
which is how the smaller sorts read already, so the claim's check needs
nothing else. The ordinary search grows every inferred sort on its own and
keeps tags as functions, which finds other models. Untyped input ignores
the setting. `tests/atp/atp_inproc_fmb_sorts.sh` covers it.

For an isolated in-process run, `THVM_TPTP_LANE=fmb:ss=N` starts solving
at uniform size `N` (1 through 64). Smaller sizes still add their ground
instances to the incremental solver. The usual size, grounding, and wall
bounds apply throughout the climb. `THVM_FMB_TRACE=1` prints setup
timings, skipped and solved sizes, multi-sorted vectors, revisits, and
slow checks of original input records.

A problem with more names than the labels a symbol may take (about 0.15
million) cannot be read at all. The front end (`tp_fof_load`) still
answers one kind of it (`fmb_positive_claim`): when every record is a
`fof` or `cnf` record without negation, equality or `$`-symbol and none is
a conjecture, its formulas build atoms with conjunction, disjunction and
quantifiers alone, so every predicate true over any domain is a model, and
the status is `Satisfiable` with no model printed. Input that is typed,
arithmetic, higher-order, pruned by premise selection or a `fof-split`
branch is not claimed. The MeSH and SUMO fact bases of MED011+1 and
NLP263+1 (0.6 and 1 million ground facts over 0.3 and 0.4 million names)
are decided this way in 3 to 4.5 s, where Vampire takes 7. The theorems
over the SUMO base (NLP260+1 to NLP262+1) and HWV132-1 (unsatisfiable)
still stop at the label bound. `THVM_ATP_FMB=0` drops the slot from the
concurrent order and makes the lane give up at once
([env_knobs.md](env_knobs.md)).

## Infinite models on number lines

No finite domain ends the search where every model is infinite: a strict
order in which everything has something above it, a dense order, an
injection that misses an element. `linear_model`
(`tools/atp_cli/linear_model.c`, the `linear-model` slot) looks for models of
one shape instead. The domain is one or two lines, each a copy of the
naturals, the integers or the rationals, with up to three points beside them.
`LM_DOMAINS` lists the seventeen kinds in the order they are tried; each gets
a share of the time that doubles from round to round, and a kind without a
model is left out from then on.

For each choice of a line or a point per argument, a slot, a function gives a
line or a point, and on a line a linear polynomial of small coefficients. A
predicate is true, false or a linear comparison. `lm_tries_function` and
`lm_tries_predicate` list the choices, simple ones first. A clause becomes one
instance for each choice of its variables' lines and points. An instance waits
for one slot that it lacks (`lm_place`), the search takes a slot that an
instance with few open slots waits for (`lm_pick`), and a slot without a value
that fits sends it back to the last slot that had a part in the failures.

An instance is tested once its slots have values, first at 32 sample points
and then everywhere: its negation is a conjunction of linear constraints that
Fourier-Motzkin elimination has to refute (`lm_refuted`), rounding the
constants on discrete lines and splitting disequations into two sides. An
elimination that ends without a refutation, or that outgrows 96 rows or 2^40,
counts as a failure, so an instance passes only when it is shown to hold.
Before a claim every instance is tested once more (`lm_verify`). The claim
needs clauses that a saturation could answer for (`g_fof_claim_why`), at most
400 of them over 64 symbols, and a function of at least one argument, without
which a finite model can do. The printed model defines the domain by
functions `line1`, .. from `$int` or `$rat` and constants `point1`, ..; typed
input gets the status alone.

The first phase of the untyped portfolio gives the search 0.01 s of 15, and
the slot tables 0.2 s. On the training problems without a refutation
(FOF, CNF and typed ones without arithmetic, outside every sample) it finds
298 models, 231 of them within 0.01 s and 54 for FOF problems of rating 1.00;
on 1,500 theorems it claims nothing. `THVM_TPTP_LANE=linear-model` runs it
alone and `THVM_FMB_TRACE=1` prints a line for each kind of domain.
`tests/atp/atp_inproc_linear_model.sh` covers it.

## What it does not do yet

* Sort-aware single-sorted climbing: past the multi-sorted search's
  budget, the single-sorted search still refutes every size on its way up.
* Function cells in the symmetry breaking beyond the constants.
* A Tseitin name or Skolem function past arity 16 (wide conjectures the
  miniscoping does not narrow) stops the builder.
