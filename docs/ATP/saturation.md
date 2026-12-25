# Satisfiable answers from a saturation

A prover answers Satisfiable (clausal input, or FOF without a conjecture)
or CounterSatisfiable (FOF with a conjecture) when it can show the axioms,
with the conjecture negated, have a model. FindProof has three such
answers:

1. a **one-element model**, checked against every input formula
   ([casc_strategy.md](casc_strategy.md), section 3.2);
2. a **clausal saturation**: the clausal pre-pass (`src/fol/sat.c`, driven
   by `fof_clausal_prepass` in `tools/atp_cli/fof_split.c`) ends with an
   empty passive set;
3. an **equational saturation**: the completion engine ends
   with an empty critical-pair queue on the ifeq encoding of a Horn clause
   set, or on a unit-equality (UEQ) problem.

This page gives the argument for 2 and 3, the conditions the code checks
before it claims, and what each refusal guards against. The finite model
builder, a fourth source, has its own page:
[finite_models.md](finite_models.md).

A claim prints its SZS line and exits 0, so inside the schedule it wins
like a proof does.

For an untyped unit-equality file, single-core `FindProof --schedule
--szs --proof` can also return an SZS `Saturation` block. After the
clausal completeness checks succeed, the writer lists each live active
clause once in TPTP clause normal form. It omits the entire block if
splitting or equality proxies would require separate interpretation, if
serialization fails, or if the clause text exceeds 16 MiB. A saturation
shows the final clause set. Checking its syntax or saturating it again
does not independently verify every inference from the input.

A checked `FiniteModel` takes precedence. If saturation finishes before
the main model search, the CLI tries the model builder within the
remaining wall and keeps the saturation on failure. Once the main
model search has already run, the CLI can print the saturation directly.
The in-process portfolio does the same after its opening saturation slot,
for up to a quarter of the wall and only when a proof is asked for.

## 2. The clausal saturation

### The theorem

Bachmair and Ganzinger's saturation theorem ("Rewrite-based equational
theorem proving with selection and simplification", Journal of Logic and
Computation, 1994): let N be a clause set that does not contain the empty clause and is
saturated up to redundancy under the superposition calculus with a
reduction ordering total on ground terms and an admissible selection
function. Then N has a model. Saturated up to redundancy means every
inference from clauses of N is redundant: its conclusion is in N, or it
follows from ground instances of N smaller than the inference's main
premise.

The given-clause loop of `src/fol/sat.c` reaches such an N when the
passive set empties: every stored clause was selected, and each selection
ran every inference of the calculus between it and the active clauses.
That holds for the Otter loop (the default) and for the Discount loop of
the `sup` lane (`cnf_set_discount`), where only active clauses simplify;
the clause choice (age and weight ratio, goal tiers) only orders the
work.
Each conclusion was stored, or deleted by a redundancy criterion; a clause
deleted later (backward subsumption, backward demodulation) was redundant
when it went, and redundancy is kept by deleting redundant clauses. Every
deleted clause also follows from the clauses that stay, so a model of the
final set is one of the input.

Before selection, the input propagation pass indexes ground unit atoms by
hash and checks the matching bucket in unit order. Definition unfolding
records which of the pass's defined symbols occur in each clause, keyed by
clause ID. New clauses get their own entries. Both scans preserve the order
of the input simplifications.

### The calculus the engine runs

An unconditional empty clause closes the search at input, including one
created by unfolding definitions. The store retains its input record so
the proof can cite the original premises. Conditional empty clauses still
close only their own branches.

* **Ordering.** A Knuth-Bendix ordering (KBO) with every weight 1 and a
  total precedence on labels (`fof_clausal_prepass_once`: label order, or
  the frequency and goal orders of `--fol-sp` / `--fol-spb`): a reduction
  ordering total on ground terms.
* **Literal ordering.** A literal is the multiset of its sides: `s = t` is
  {s, t}, `s != t` is {s, s, t, t}, a predicate atom A is A = TOP with TOP
  below every term. Literals compare by the multiset extension
  (`cnf_lit_gt`, common elements cancelled syntactically, which is stable
  under substitution). The engine used to compare whole atoms as terms
  (`eq(s,t)` against `p(u)` by KBO), which is not the ordering the theorem
  is proved for. The superposition mode of the `sup` lane (`cnf_set_sup`)
  orders literals by `cnf_lit_cmp` instead: every equation below every
  predicate literal, predicate literals by their atoms, equations by the
  same multiset extension. That is this ordering for the term ordering
  that compares atoms above all terms and KBO within each kind, which is
  also a reduction ordering total on ground terms (atoms never occur
  inside terms).
* **Selection.** `--fol-select` 1 (first negative literal, the default) or
  3 (largest negative literal), else the maximal literals. Selecting a
  positive literal (`--fol-select=2`) is not admissible. Vampire's
  SelectSmallestNegLit (`--fol-select=19`, Vampire 32) is admissible.
  With normal polarity `cnf_esel` compares weights only among negative
  literals, breaking ties in reverse input order. A unit or a clause with
  no negative literal takes the ordinary maximal-literal path. The same
  checks on ordering, deleted clauses and completeness still apply.
* **Inferences.** Resolution, superposition into positive and negative
  literals (from the larger side of a maximal positive equation, into an
  eligible literal), equality resolution, factoring and equality
  factoring. Binary resolution visits each pair of active and given
  clauses once and checks both clauses' eligible literals for complementary
  pairs. Superposition visits both source and target assignments. The
  position walker polls the deadline even when no root matches. It keeps
  separate positions for repeated subterms and renames just the selected
  subterm for unification. Only a successful match needs the rest of the
  target atom. Ground targets need no renaming. Ordered superposition
  checks the instantiated source and target sides after
  unification. Superposition from a variable side X fires only when X
  occurs in no other literal of its clause except as a whole side of an
  equation (`cnf_paramod_dirs`, Vampire's `checkSuperpositionFromVariable`):
  an atom or a function term holding X lies above X in every instance, so
  the literal holding it lies above the equation, which then is never
  maximal. Each inference fires under the ordering restrictions or with fewer
  restrictions; extra inferences cost time, never completeness. Two holes
  were closed for the claim: an equation superposed into ITSELF (the same
  literal of a renamed copy) was skipped, which loses `f(g(X)) = g(f(X))`
  from `f(f(X)) = g(X)` (`tests/atp/data/saturation/self_overlap.p`: the old
  pre-pass "saturated" on that unsatisfiable problem), and equality
  factoring used only the left side of each equation (equality is
  symmetric; the calculus factors any side that is not smaller than its
  partner).
* **Redundancy deletions.** Tautologies (complementary literals, `s = s`),
  multiset subsumption (`fol_subsumes`: injective literal matching, so a
  subsumer is never longer than the clause it deletes), and demodulation by
  oriented unit equations. Subsumption and subsumption resolution follow
  Vampire's `MLMatcher` by checking which targets still match under the
  current bindings. They try the most constrained literal first and
  abandon a branch when a remaining literal has no candidate. Candidate
  masks cover the first 64 target literals. Forward subsumption indexes
  each conditional empty clause by its first AVATAR guard. A target probes
  its own guards and must contain the entire refuted set. These entries
  have no pivot, so subsumption resolution skips them.
  Backward subsumption resolution also filters on the first argument's
  constructor unless the pattern starts with a variable argument or a
  possibly symmetric equation. If a target contains both signs of one predicate,
  both signs index all its first arguments to preserve the order of the
  two resolution passes.
  Demodulation replaces C by C'
  when `l = r` rewrites C with its instance `l' = r'`; C is redundant only when
  `l' = r'` is smaller than C. That holds at a strict subterm of a side,
  in a negative literal and in a predicate's arguments, but at the top of
  a side of a positive equation `l' = t` it needs `t > r'` or another
  literal of C above {l', r'} (`cnf_demod_top_ok`, used by forward,
  backward and input demodulation alike). Without the check the engine
  rewrote `f(a) = c` with `f(a) = b`, where `b > c`, to `b = c`, deleting
  a clause that is not redundant. Vampire's `drc` (`--fol-drc`) varies the
  check: `1` encompassment (a clause of more than one literal always, a
  unit when `l'` is a proper instance of `l`), `3` the ordering check on
  negative equations too, `2` none.
* **Rewrites the claim does not cover.** Under `--fol-drc=2` a top rewrite
  that neither the ordering nor encompassment admits, and every forward
  literal rewrite (`--fol-flr`, Vampire's `flr=on`: the literal becomes the
  smaller side of an equivalence two active clauses state; the conclusion
  and one clause of the pair imply the original, but that clause need not
  be smaller), count in `g_fol_loss.total`. Vampire calls a run with either option
  incomplete (`Options::complete`, `Shell/Options.cpp:3500-3540`). When
  pairing clauses for literal rewriting, both literals must share a single
  variable renaming. The matcher tries both sides of an equality in either
  order, so `X=Y | ~R(X,Y)` pairs with `U!=V | R(V,U)`.

### Congruence subsumption

The `ueq-guarded` lane checks positive unit equations at selection in the
Discount loop. If both sides have the same outer function, each pair of
corresponding arguments must be identical, an instance of an active
unconditional equation, or congruent by the same test. Both sides of a
rule must match under one substitution. The test tries either orientation.
It skips stale clauses, the selected clause itself and split contexts.
Depth and time limits only forgo the simplification.

For example, `f(X,Y) = f(Y,X)` makes `s(s(f(a,b))) = s(s(f(b,a)))`
redundant. In every ground instance, each rule instance relates proper
subterms of the two outer sides. It is therefore strictly smaller in
the multiset extension of the term ordering. Congruence gives the
outer equation from those smaller premises. A rule matching the whole
equation lacks that size argument, so the test only uses rules below
the root. The broader forward ground joinability test still prevents a
saturation claim.

`tests/atp/atp_inproc_ueq_guarded.sh` exercises both an infinite model
(an injective successor missing zero) and a contradictory extension.
`tests/atp/test_fol.c` checks the matching and retirement conditions.

### Complementary units modulo associativity and commutativity

The in-process option `THVM_TPTP_LANE=cfg:ac_cancel=1,...` can close two
binary predicate units. One is ground. In the other, both arguments are
products ending in the same variable. Only explicit, unconditional input
equations for associativity and commutativity authorize the rewrites.
The search matches ground factors with multiplicity. The unmatched
factors on each side must give the same nonempty product.

`src/fol/ac_cancel.c` plans rotations and adjacent transpositions before
constructing a proof. Every rewrite cites one of the equations, and
ordinary resolution with the variable-bearing unit closes the proof.
There is no assumed cancellation law. Both activation orders are allowed.
The operation is off by default. It requires superposition, excludes
set-of-support and guarded premises, and inspects at most the first 64
partner IDs during the first 256 steps. Products have two to eight
factors per side. The selected units have weight at most 128.
`tests/atp/test_fol_ac_cancel.c` exercises grouping, repeated factors,
proof ancestry and refusal cases.

### What the code checks

`cnf_saturation_complete` (`src/fol/sat.c`) and `fof_sat_claim`
(`tools/atp_cli/fof_split.c`) claim only when all of these hold:

| condition | refused because |
| --- | --- |
| the run ended `ATP_QUEUE_EMPTY` | a step cap or wall ends with work left |
| a KBO, or an LPO with a total precedence; no RPO or WPO | the term ordering must be total on ground terms |
| any selection but 2, 5, 8, 11 to 14, 24 and 27 | the others take a negative literal or fall back to the maximal ones (`cnf_select_complete`) |
| under Vampire's generation, superposition on wherever the input has equations | without it equations only rewrite |
| binary resolution (no `--fol-br=0`) | it is a required generating inference |
| reversed polarity (`--fol-rev-pol`) only under `--fol-vgen=1` | it selects positive literals (below) |
| no set of support (`--fol-sos`) | it skips inferences between axioms |
| no LRS discard (`--fol-lrs`) | the limited-resource strategy throws clauses away |
| unrestricted ground joinability disabled | only the proper-subterm congruence test above certifies its deletions here |
| Vampire's literal ordering not with `lcm=reverse`, and once an equation was stored only if every live active clause is covered (`cnf_vlit_covers`) | `--fol-vq=1` or an enabled `s2pl`, also with `vq=0` or passive-only `vq=2`, ignores the signs of equations, which the superposition theorem needs (below) |
| without AVATAR: no parked clause; with AVATAR: no unknown CDCL solve, every TRUE guard has its component, every split/refutation event holds in the final model, no active clause is parked and every live active clause was given, unless the clause that simplified it under its own assumptions is in the final saturated set, directly or through the clauses that retired it as redundant, or that set reduces it (`cnf_parked_redundant`) | ensures the active saturated set covers the whole input under the final model |
| `g_fol_loss.total == 0` | a clause or conclusion past the lane's literal or variable bound, a failed allocation, a position below `CP_MAX_DEPTH` (64) never superposed into, a rewrite above; under Vampire's generation order (`--fol-vgen`), a key the substitution trees do not take (deeper than 256) and a conclusion its walkers stop on (deeper than 512): the trees leave the partners out, and the conclusion is dropped |
| the state held the whole clause set | a SInE cone, a node wider than `REWRITE_MAX_ARITY`, or an atom left as `$true` / `$false` leaves part of the problem out |
| not a fof-split branch | a branch is one case of a case split |
| `g_fof_claim_why == NULL` | the input read as the problem means it (below) |

Vampire's literal ordering also puts a negative literal below its
complement, where the theorem puts it above. In clauses without equality
that makes no difference. The ordering compares two literals by their
atoms, whatever their signs, and falls back on the sign for equal atoms
only. A ground clause that holds an atom with both signs is a tautology,
which the argument never needs, so in every other ground clause the same
literals are maximal under both orderings. The selections and the
redundancy tests then are those of the theorem. `lcm=reverse` compares the
atoms of negative literals the other way round, which is no ordering of
atoms, and is refused. `eq_seen` records any stored clause with an
equality, also one deleted later.

With equations the two orderings may differ: the theorem ranks `a != b` as
the multiset {a, a, b, b} and so above `a = c` for a > c > b, and Vampire's
ordering ranks it below. The theorem holds for any selection that takes a
negative literal of a clause or every maximal one, so the claim asks this of
the final set. In each live active clause the literals that took part in
inferences must include a negative one, or every literal that is maximal
under the theorem's ordering. If one clause fails, the saturation is
refused.

Reversed polarity, Vampire's negative selection numbers, is the same
search on other clauses. Replace every predicate but equality by its
complement: the clauses change their signs, and a model of the new set gives
one of the old. An equality keeps its sign in both sets, and the selection
reads it by that sign (`cnf_sel_sign`). Of the other literals the selection
takes those that are negative in the new set, and under `--fol-vgen=1`
factoring and the maximality test after a unifier read their signs there too.
Resolution, superposition into a predicate and the redundancy tests do not
depend on the sign. The literal ordering does only between a literal and its
complement, which a clause other than a tautology never holds both.

A refusal names its reason (`cnf_saturation_gap`), the in-process entry
under `THVM_FOL_TRACE_GIVEN=1` only.

Vampire-order generation records allocation failures that prevent indexing
or retrieval. An incomplete substitution-tree insertion disables that index
for the rest of the lane. Scratch enumeration and partner collection discard
partial results on allocation failure, and startup frees partially allocated
tables before returning to the caller.

The pre-pass works the SInE (Sine Qua Non axiom selection) cone first on
large inputs; a cone that saturates is retried on the full set, which can
claim.

`--fol-sos=1` restricts generating inferences to those with a
conjecture-descended parent. `--fol-sos=2` also inserts background
clauses directly into the active indexes during loading.
`--fol-sos=3` also makes every literal in those initially active
input clauses eligible, as in Vampire's `sos=all` mode.
Under `vorder=2` the last two only make the axioms active, as Vampire does:
a definition that the search introduces is no goal clause and still acts on
them (`tests/atp/atp_inproc_follow_rules.sh`).
When integer inequality normalization replaces a background input,
the initially active replacement retains that eligibility even with
zero lookahead delay. Later inferences use the lane's selector.
See `tests/atp/atp_inproc_sos_normalized.sh`.
The modes retain provenance and can report a refutation. Queue
exhaustion gives up.

### Term ordering and symbol precedence

`--fol-lpo=1` uses lexicographic path ordering (LPO). `--fol-lpo=0`
uses Knuth-Bendix ordering (KBO). The first-order encoding applies a
symbol precedence to either ordering.

| Flag | Values |
| --- | --- |
| `--fol-sp` | `0` symbol label order, `1` frequency (rare symbols rank higher), `2` reverse frequency, `3` arity, `4` reverse arity |
| `--fol-spb` | `0` none, `1` goal symbols first, `2` symbols in unit clauses first, `3` goal symbols first, then unit-clause symbols within each group, `4` input symbols first, `5` introduced symbols first. Modes 4 and 5 require a precedence other than occurrence order. |

Frequency and arity are counted over the input of the clausal attempt.
The boost has priority over the symbol precedence. The encoded symbol
label breaks ties. The goal and unit tiers follow Vampire's
[ordering implementation](https://raw.githubusercontent.com/vprover/vampire/1b13eaf/Kernel/Ordering.cpp).

After Vampire's preprocessing (`tools/atp_cli/vampire_pp.c`) the tiers
also read the clauses it started from, as Vampire's signature does
(`Shell/Property.cpp:684-686`): a symbol of an input goal clause stays a
goal symbol when the goal transformation rewrites the goal, a symbol of
an input unit clause stays a unit symbol, and a symbol that definition
unfolding removed keeps its place in the precedence. Frequencies count
the final clauses only. The precedence weights (`kws=precedence` and its
inverse) rank those symbols too, functions and predicates apart
(`Kernel/KBO.cpp:428-433,699-701`).

A typed lane that selects axioms before sort erasure (`tfa_fsine`) hands
the clausal attempt a part of the problem. That part is no census of the
signature, so such a lane reads the final clauses alone and gives
functions and predicates one joint rank: ranked apart over the few
symbols seen, a definition's constant would weigh as much as the term it
names (`tests/atp/atp_inproc_sww642.sh` holds a proof that depends on
it).

### From the clauses to the problem

An in-process `cfg:` lane can set `max_lits` from 64 to 255 for
generated clauses. The default is 64, and the clausifier still chunks
input disjunctions past 64. Subsumption masks cover the first 64 target
literals, so a match that needs a later literal leaves the target in
the search. `max_vars=1..128` discards clauses exceeding the selected
variable count. With the setting omitted, the engine retains clauses
past the 128-variable rename-apart range and records a loss. Each
discard contributes to the lane's loss count.

The clausification is equisatisfiable: negation normal form and naive
distribution are equivalences; Skolemization, Tseitin definitions (both
directions emitted) and the chunking of a clause wider than 64 literals
(pieces linked by named atoms) preserve models in the direction needed (a
model of the input extends to the new symbols, and a model of the clauses
restricted to the input signature is a model of the input). So a model of
the clauses is a model of the axioms with the conjecture negated.

Skolemization drops the universal binders, which needs every binder to
bind its own variable. The TPTP reader of the FOF front end keys a
variable by its name within a record, so in `(! [X] : p(X)) | (! [X] :
q(X))`, or under a binder that shadows another of the same name, both
binders had one id and became one variable: `p(X) | q(X)`, weaker than the
formula. A refutation of weaker clauses is still a refutation, so proofs
never showed it, but their saturation is no model: LCL646+1.005, a
Theorem, saturated and was claimed CounterSatisfiable. `fol_rectify`
(`src/fol/cnf.c`, run first in `fol_skolemize`) gives each such binder a
fresh variable; `tests/atp/data/saturation/rebound_or.p` (non-Horn) and
`rebound_nested.p` (Horn) are the regression cases.

That needs the parsed formulas to mean what the problem means.
`fof_claim_refusal` refuses: numbers,
distinct objects and `$`-symbols (TPTP interprets them; the clauses read
them as plain constants), arithmetic input (`g_cli_tfa`: its theory axioms
are incomplete, and a conjecture that arithmetic decides is folded to
`$true`), polymorphic input (`g_cli_tf1`: a model of the translation need
not be a TF1 model) and higher-order input (`g_cli_thf`: the applicative
encoding is incomplete), a name used at two arities or as both predicate
and function, a quoted atom aliasing a plain name, a role outside the
axiom/conjecture family, an unread record kind, and a comment left in the
text. Booleans as terms (TX0) are translated to TF0 by definitions and the
axioms of a two-element sort ([typed_first_order.md](typed_first_order.md)),
which keeps models, so their claims stand. A search with one equality per
sort may claim its saturation
([typed_first_order.md](typed_first_order.md#many-sorted-search)). A model
over one domain of all sorts, the one-element claim or the grounding of
[function-free problems](epr.md), may not (`fof_model_refusal`).

## 3. The equational saturation

### Unit equalities

On a UEQ problem the completion engine runs unfailing completion under a
ground-total reduction ordering. When the critical-pair queue empties
with the goal's sides in different normal forms, the final system is
ground convergent, so the axioms do not entail the ground goal and the
negated goal has a model. That argument was in place before; the claim now
also needs:

* **exactly one goal** (`g_cli_n_goals`). The engine proves several
  negative units as a conjunction, so its saturation can leave one goal
  open while another is refuted: `tests/atp/data/saturation/multi_goal_ueq.p`
  was claimed Satisfiable while it is Unsatisfiable;
* **no critical pair lost to a bound** (`g_atp_bench_lossy`): the queue-size
  cap, the LRS horizon, the per-pair and depth caps of critical-pair
  generation, and the opt-in generation gates (DRC needle, no overlap below
  Skolem functions, the one-star restriction, simpler-join, pop-time ground
  joining);
* no arithmetic, TF1 or TH0 input (`g_cli_tfa`, `g_cli_tf1`,
  `g_cli_thf`), as for the clausal claim, on every route to the engine;
* the existing refusals: an unorientable rule without unfailing critical
  pairs, an existential goal (narrowing is budgeted), the lossy weight and
  size caps, encompassment demodulation, simpler-join, pop-time ground
  joinability, a random selection ratio.

### Horn sets through the ifeq encoding

`tools/atp_cli/fof_equations.c` builds the equational problem from the
clausified input. It records negative clauses during axiom encoding,
then emits the goal and its helper equations. The CLI controls case
selection and scheduling around those passes.

The FOF front end encodes a Horn clause `s1 = t1 & ... & sn = tn => l = r`
as the unit equation `ifeq(s1, t1, ... ifeq(sn, tn, l, r) ..., r) = r`
next to `ifeq(X, X, Y, Z) = Y`, a predicate atom `p(u)` as `p(u) = true`,
a single negative unit as the goal, and several negative clauses through a
funnel: each becomes `ifeq(..., false, true) = true` and the goal is
`false = true` (Claessen and Smallbone, "Efficient encodings of
first-order Horn problems in equational logic", IJCAR 2018).

The encoding is sound (any model of the clauses extends to `ifeq`, `true`
and `false`: `fof_prepass.c` has the case analysis) and complete: if the
Horn set has no model, its least Herbrand model makes every atom of some
negative clause true, every fact of that model comes from a unit-resulting
derivation, and the encoding replays each step as rewriting (the
conditions of an instance rewrite to equal sides, `ifeq(X, X, Y, Z) = Y`
fires, the conclusion's sides become equal), so the goal is provable.
Contrapositively, a saturation that leaves the goal open is a model of the
Horn set.

`cli_strategy_complete` (`tools/atp_cli/szs.c`) adds, through the FOF front
end (`cli_fof_claim_ok`):

| condition | refused because |
| --- | --- |
| no or-encoded clause (`g_fof_or_ncl == 0`) | the or-lane is sound for refutations but has no case split |
| no axiom dropped as oversized (`g_fof_dropped_n == 0`) | the table is then a subset of the problem |
| not a fof-split branch, no empty clause at clausification | a branch is one case; an empty clause is a refutation |
| `g_fof_claim_why == NULL` | as for the clausal claim |
| a whitelisted environment | below |

### The passes between the encoding and the engine

A pass that adds clauses keeps every claim: a model of a superset is a
model of the set. A pass that removes or rewrites axioms needs its own
argument or a refusal.

| pass | effect on a claim |
| --- | --- |
| Horn release (`tp_horn_release`, backward chaining) | adds consequences only: kept |
| canonical presentation (`tp_canon_input`) | renames and reorders: kept |
| TF0 erasure (`tff_erase.c`) | satisfiability-equivalent by monotonicity ([typed_first_order.md](typed_first_order.md)): kept |
| wide-functor currying (`tp_curry_wide`) | complete on unit equations (`curry.c` has the argument); a dropped oversized unit refuses (`g_curry_dropped`) |
| SInE axiom selection | removes axioms: refuses (`g_cli_sine_applied`) |
| premise selection on the text (`tp_sine_text`) | removes records before parsing: refuses (`g_tp_text_pruned`) |
| the equals encoding of existential goals | refuses (`g_cli_equals_applied`) |
| definition unfolding | rewrites and removes definitions: refuses (`g_cli_defunfold_n`) |

### The environment

The engine has many knobs, and most move it off the configuration this
argument covers. Inside a schedule slice, and on every run through the
FOF front end, a claim needs every `THVM_ATP_*` variable to be one of: the
Waldmeister preset (`THVM_ATP_WALDMEISTER`) and `THVM_ATP_UNFAILING`;
front-end switches that only skip a pass (`HORN`, `FOF_SAT`,
`FOF_SAT_WALL`, `FOF_SINE`, `FOF_SLICE`, `CANON_INPUT`, `CURRY`, `SINE`);
and process plumbing (`SCHED_MAX_PAR`, `RSS_ABORT_MB`, `HISTORY_EXPORT`)
(`cli_env_claim_safe`). The clausal pre-pass knobs (`THVM_FOL_*`) never
reach the engine, so in the CASC schedule the `wm` and `bare` slices and
every FOF-pack slice that varies only the pre-pass can claim; the clausal
claim reads only the pre-pass configuration, so it fires in any slice
whose pre-pass runs complete. A direct UEQ run keeps the older
blacklist. `THVM_ATP_FOF=0` (`--fof=0`) refuses every claim: it reads any
input with the unit-equality reader, which skips `fof()` records and
misreads a clause of several literals (`fof_off_mixed.p`).

## Validation

Against the TPTP library (TPTP 10.0.0), 30 s per problem with the CASC
command line on one core (`THVM_ATP_SCHED_MAX_PAR=1 bin/FindProof
--schedule --szs --proof --wall=30`, the lane sequence of
[casc_strategy.md](casc_strategy.md) section 3.3), eight problems at a
time:

| set | problems | Satisfiable / CounterSatisfiable claims |
| --- | --- | --- |
| Unsatisfiable or Theorem, CNF | 611 | 0 (326 proved) |
| Unsatisfiable or Theorem, FOF | 589 | 0 (244 proved) |
| Horn CNF, Unsatisfiable (earlier base) | 400 | 0 (303 proved) |
| typed (TF0, TF1, TFA, TX0), Theorem or Unsatisfiable | 300 | 0 (176 proved) |
| higher order (TH0, TH1), Theorem or Unsatisfiable | 200 | 0 (85 proved) |
| the gap list, Unsatisfiable, Theorem or ContradictoryAxioms | 28 | 0 (6 proved) |
| the gap list, Satisfiable or CounterSatisfiable | 33 | 14, all right |
| `tests/atp/soundness/` (with `model/`) | 31 | 9, all right |

The Horn row and the gains below were measured on an earlier base,
before the `sup` lane, the TF1, TH0 and TFA decision front ends and the
AVATAR solver fix: there the Unsatisfiable or Theorem rows also had no
claim (286 and 221 proved) and the gap list 9. The first 398 problems of
the gain run, rerun on the current branch, gave the same claims.

The claims gained, on the problems rated below 1 (main without the claim
against this branch, same command line):

| set | problems | claims before | claims after |
| --- | --- | --- | --- |
| CNF, Satisfiable | 1144 | 217 | 447 |
| FOF, CounterSatisfiable | 810 | 150 | 307 |

387 problems gained a claim and none lost one. The same run proved one
of these problems, SWW938+1 (CounterSatisfiable), a Theorem: the
fof-avatar lane refuted it with `--proof` and gave up without it. Every
clausal step of that proof checks (CheckProof with
`THVM_PROOFCHECK_DBG=1`); the unsound step is the last one, the AVATAR
SAT refutation: the 490 propositional records it cites are satisfiable,
and they come out unsatisfiable only as the solver then read them. Five
of them name the same guard on both sides (`~spl130 | spl2 | spl130`),
the split of a clause derived under guard a whose component is a's own,
and `cnf_dpll` propagated that guard as a unit instead of counting the
clause satisfied. That solver bug is fixed at its source in d9c3ebb0
(test `fol/avatar-dpll-guard-both-sides`, now
`fol/avatar-sat-guard-both-sides` over the CDCL guard layer that
replaced `cnf_dpll`, [avatar.md](avatar.md)); with that fix alone the old
build gives up on SWW938+1 in both modes. The `--proof` run reached
those records because its AVATAR guard memo matched a re-derived
component against the corpse of a deleted clause that `--proof` keeps,
where a plain run spends a fresh guard. The corpse was unchanged and
named the same component, so the match was not itself unsound, but it
made the proof output change the search; the memo now reads live
clauses only (`cnf_guard_find`, `src/fol/sat.c`, test
`fol/avatar-guard-memo-live-only`), so `--proof` changes the output and
never the search. The answer was a refutation, not a claim of this page.

`tests/atp/test_atp_saturation.c` runs the problems of
`tests/atp/data/saturation/`: claims on saturated Horn and non-Horn sets,
no claim from the or-encoding alone, under a lossy knob or with the FOF
front end off, the unsatisfiable controls, the self-overlap and
multi-goal cases, and the two rebound-binder theorems.

## Not covered

* The clausal pre-pass on Horn input: it runs only when some clause is
  or-encoded, so a Horn set is decided by the equational route, or by the
  `sup` lane's attempt without AVATAR.
* A Horn set whose single negative unit has variables (an existential
  goal) and the equals encoding of it.
* Orderings other than KBO in the clausal engine, and selections other
  than the negative ones.
