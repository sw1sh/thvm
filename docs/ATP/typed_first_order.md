# Typed first-order input (TF0, TFA, TX0, TF1, TX1)

`bin/FindProof` reads TPTP's typed first-order form without polymorphism
(TF0: `tff(...)` records with sort declarations and typed binders), with or
without arithmetic (TFA: the sorts `$int`, `$rat` and `$real`, numerals and
the arithmetic symbols) and with or without Booleans as terms (TX0: `$o`
arguments and variables, formulas as terms, `$ite` and `$let`), and with
rank-1 polymorphism (TF1: type constructors, polymorphic symbols with
explicit type arguments, type variables), including rank-1 polymorphism with
Booleans as terms (TX1), by translating it to untyped
first-order form (FOF) before the FOF front end reads the problem. No later
stage sees a sort: the clausifier, the encodings, the clausal pre-pass and
the completion engine run on the translated problem as on any FOF problem,
and the SZS status is the FOF one (Theorem when the conjecture is proved).
FindProof passes its generated Waldmeister problem to completion in memory.
`--keep-pr` writes the problem and runs completion through the `.pr` file
reader. Both inputs use the same signature, ordering and term parser.
The completion proof writer in `tools/atp_cli/completion_proof.c` renders
the derivation into a caller-owned stream. It resolves equation leaves to
their clausification records and emits the closing rewrite chain. FindProof
adds its SZS status and process time limits around the writer.

The code is `tools/atp_cli/tff_erase.c`, with the arithmetic in
`tools/atp_cli/tff_arith.c` (numerals, evaluation, axioms),
`tools/atp_cli/tff_poly.c` (normal forms) and `tools/atp_cli/tff_valid.c`
(the decision procedure), the Booleans in `tools/atp_cli/tff_fool.c`,
polymorphism in `tools/atp_cli/tff_tf1.c` and their combination in
`tools/atp_cli/tff_tx1.c`. The TPTP parser in `tools/atp_cli/ifeq10.c`
reads the typed declarations, binders, numerals, and FOOL term forms.
`tools/atp_cli/main.c` calls it on the preprocessed text (includes spliced,
comments dropped) when the problem holds a `tff(` or `tcf(` record, before the
quoted-name and number renames.

TPTP tells `color/1` from `color/2`, while the reader knows a symbol by its
name. `tools/atp_cli/tff_arity.c` therefore renames the text first: each arity
of a name that is declared with several, but the smallest, gets a name of its
own (`color_a2`), and the output restores it. The checker finds the problem
that a proof cites and renames both alike. When the text already holds one of
the new names, it is left as it is and refused.

## In-process TPTP proof search

`TFindProof["TPTP" -> text, specs, TimeConstraint -> seconds]` calls
`thvm_wl_tptp_solve` in the THVMLink library. It uses the same typed
reader, arithmetic decision and TSTP certificate emitter as FindProof.
If the front end leaves an open problem, the clausal pre-pass and
superposition configurations run in sequence over one clausification.
Each attempt gets a deadline within the call's wall time.

A TFA problem first runs a fitted table of short slots, `TPTP_TFA_SLOTS`
up to 2,000 clauses and `TPTP_TFA_LARGE_SLOTS` above (2.4 s and 2 s of a
15 s wall). `tools/casc/fit_slots.c` picked them from 111 lanes run alone
for 2 s each on 476 training problems that the arithmetic decision leaves
open. Most of the strong ones are Vampire's casc strategies for TFA
(`TPTP_VT_LANES`): on software verification inputs of 60,000 clauses
`vt-dis+11_1`, lookahead selection with LPO and no forward subsumption
resolution, closes proofs that no other lane finds. A slot name can carry
fields (`vamp-n10,tha=1`), and a lane that wants another encoding of the
arithmetic loads the problem again. The next slot takes that load as it is,
so the table orders slots to share loads. The load's time does not count
against the slot. After the table the phase's own load comes back.

From a fifth of the wall on, the lanes of
[Vampire's schedule](casc_strategy.md#vampires-schedule) for arithmetic run
to the deadline (`TPTP_TFA_SCHEDULE`). They have an equality per sort and no
sort tags ([Many-sorted search](#many-sorted-search)).

A typed problem without arithmetic goes from the clausal lanes to the
[model searches](finite_models.md) at a fifth of the wall, and then to the
first-order schedule on the many-sorted clauses. The first slot there,
`TPTP_TF0_SLOTS`, is a strategy that saturates small sets in under 0.1 s.

Set `THVM_TPTP_LANE=vc-tfa-lrs+1002_1` to run the TFA strategy in isolation.
The lane uses the Otter given-clause loop with a lexicographic path ordering,
formula SInE and set of support on the axioms. It loads no theory axioms and
uses the engine's ground arithmetic checks for AVATAR components.

`FOF_SUP_TFA_AX2` and `FOF_SUP_TFA_NAT` (`tools/atp_cli/fof_split.c`) name
the attempts of the longer lists that a per-attempt sweep of the TFA
problems (each attempt alone for 5 s, on each encoding) found strongest on
that encoding but slotted too short or too late there: the LPO attempts
`vamp-lpo-sac`, `vamp-lpo-rev`, `tfa-lpo-sos` and `tfa-lpo` (and `vamp-sos`).
They prove ITP390_1, SYO523_1, NUM858_1 and ARI184_1 in under a second of
their own, where the long lists reached them after 10 s or not within 15 s.
FindProof selects them with `--fof-sup-only=tfa-ax2` and `tfa-nat`.

The solver uses a private term heap and owns its transient allocations.
The LibraryLink entry releases them on success, malformed input, resource
exhaustion and deadline expiry. Wolfram Language decodes the status and
proof, reads cited input names as `"UsedAxioms"`, and parses proof records
for `"ProofSteps"`. `$TPTPInProcess` is true when the native entry loads.

Typed clause form (`tcf`) uses the same sort declarations and type
erasure as `tff`. Its formula is a disjunction of literals with optional
universal binders. A binder scopes over the entire clause, including a
clause written without parentheses. The solver keeps input formula names
in the proof's source annotations.

When the TF0 proof writer recovers the sorts, it declares AVATAR's
fresh split names as Boolean constants and retains the typed definitions
that tie those names to their closed components. The same records are
available through LibraryLink and FindProof.
The writer recovers a Skolem function's argument and result sorts across
its uses. The `bind` annotation retains the function application from
the Skolemization step. The tag erasure turns universal sort-tag
fixed-point axioms into reflexive tautologies.

The strict integer checker can replay explicit AVATAR definitions of
single ground literals. It checks each fresh Boolean name, its declaration
and its defining equivalence before use. A component clause must cite
the definition and may use either direction of the equivalence.
Ground resolution against the component carries its signed guard
alongside the other residual literals. A split must expand to the
cited ground clause with the same signed literals and multiplicities.
A contradiction must retain all signed guards of its premise.
If a guard uses a Skolem witness, the proof writer places its
introduction and ancestors before the guard definition. To check the
empty clause, the checker propagates units from the cited splits and
contradictions alone. For named guards it may also split on an unassigned
guard and must refute both branches. A limit of 16 nested decisions and
1,048,576 literal inspections bounds the search. An unresolved branch
leaves the proof `Unknown`. See
`tests/atp/native_tff_avatar_guards.sh` for the six-guard proof and
refusal cases. The two-assumption case in
`tests/atp/native_tff_guard_resolution.sh` resolves the base equation
under one guard with a disequality under the complement of another.

Run `tests/atp/atp_inproc_swc432.sh` with the in-process solver,
FindProof and SWC432_1.p for a nonlinear example. The checker compares
both branches of the original piecewise definition under the same
variable renaming. In a ternary recursion, repeated replacements in
the product must use the same instance and retain every signed guard.
Rewriting a ground disequality preserves the target assumption and
instantiates any source comparison at the same site. Evaluation can
discard the disequality if its sides expand to identical polynomials.

## The translation

Erasing the sorts outright is unsound. With a sort `a` of one element
(`![X: a, Y: a]: X = Y`) and a sort `b` of two (`b1 != b2`), the typed
problem has a model, but its erasure says that everything equals everything
and contradicts `b1 != b2`, so it proves any conjecture
(`tests/atp/data/tff/card_counter.p`). The translation follows Claessen,
Lilliestrom and Smallbone, "Sort It Out with Monotonicity: Translating
between Many-Sorted and Unsorted First-Order Logic" (CADE 2011), with their
typing functions:

1. **Monotonicity.** A sort is monotonic when, after clausification, no
   variable of that sort is a whole side ("naked") of a positive equation.
   The check reads polarity on the formulas instead of clausifying: a
   conjecture is negated, an equivalence puts both sides under both
   polarities, and a variable counts when its binder is universal in a copy
   of the formula where the equation is positive. A variable bound by `?`
   under positive polarity becomes a Skolem term and does not count. A sort
   that occurs nowhere naked in a positive equation is erased as it is.
2. **Tags.** Each nonmonotonic sort `s` gets a fresh function `tag_s` (the
   name avoids the problem's symbols). Every naked occurrence counted above
   becomes `tag_s(X)`, every function `f` of result sort `s` that the
   formulas use gets the axiom `![Xs]: tag_s(f(Xs)) = f(Xs)` (constants
   included), and when no function has result sort `s` the axiom
   `?[X]: tag_s(X) = X` stands in. A binder over `s` that can be existential
   (a `?` under positive or both polarities, a `!` under negative or both)
   is restricted to the fixed points of `tag_s`: `?[X: s]: F` becomes
   `?[X]: (tag_s(X) = X & F)` and `![X: s]: F` becomes
   `![X]: ((tag_s(X) = X) => F)`.
3. **Erasure.** Every sort is now monotonic, and all of them are dropped:
   binders lose their sorts, type declarations are dropped, predicates
   (result sort `$o`) keep their arguments. A `question` is proved as a
   `conjecture`.

A problem whose formulas use a single sort is erased without tags, since its
typed and untyped models are the same. A binder without a sort, and a
symbol without a declaration, have TPTP's default sort `$i`. Record names
are kept, so a proof's leaves cite the input's records (with their erased
formulas); the tag axioms are named `tag_s_1`, `tag_s_2`, and so on, and a
proof cites them as `introduced(definition, [new_symbols(definition,
[tag_s])])`, like the encodings' helper axioms.

For a sort whose spelling requires quotes, such as `'Array[Int,Int]'`,
the tag base is `tag_sortN`. The index counts all nonmonotonic sorts
in discovery order, starting at one. Erasure and strict replay share
the allocation of fresh tags. Original names can contain the brackets
and function signature punctuation used by the array problems, and
embedded dollar signs such as those in `'fun_app$e'`. A quoted
uninterpreted symbol beginning with a dollar sign must remain quoted.
Built-in sorts, predicates and arithmetic operations stay reserved.
Names beginning with `int_` may be uninterpreted only in the absence
of arithmetic. The checker compares full original names of up to
4096 bytes. Generated proof names still require plain words. Names with
escapes remain outside this replay path. See
`tests/atp/native_tf0_quoted_sort.sh`.

The original problem can be larger than the proof. The checker allows
49152 original records including declarations and 2097152 formula and
term nodes for erased replay, and any number of records step by step. Direct typed lifting retains limits of
2048 original records and 32768 nodes. Depth must stay below 256
for direct input and 640 for erased input and its proof signature.
The signature traversal processes up to 4096 leading universal binders
iteratively. Each binder consumes one node.
The checker reads the entire input before any premise selection,
including formulas absent from the certificate. This includes checking
both operands of exclusive disjunction. An erased certificate may use
up to 40960 steps, 1024 signature symbols in addition to AVATAR names
and 524288 nodes in the signature traversal. The higher-order helper
and direct typed lifting retain the 512-step limit.

An erased proof involving both real and integer sorts may use a
restricted set of purely first-order transformations and resolution.
No interpreted arithmetic rule is available on that path. The checker
keeps the encodings of the two sorts separate. ITP314_1 uses this
case. SWW068_1 exercises a prefix with 2110 binders. See
`tests/atp/native_tff_large_order.sh`.

For a direct axiom refutation such as ARI749_1, a separate path keeps
the entire original signature sorted. It accepts up to 512 originals
and 64 proof records. Each cited formula must use integer or declared
user sorts. Other formulas, including those over the reals, must still
typecheck. A normalization may eliminate a nonrecursive existential
definition by capture-free substitution. Integer order steps check
asymmetry, translation by the same addend, the discrete successor law
and exact ground sums. To close a proof from `![X:$int]: $less(K,X)`,
the checker instantiates the variable at the cited integer K.
`tests/atp/native_tff_shift_order.sh` exercises the proof and changes
to its original declarations, witnesses and order laws.

HWV051_5 and HWV051_6 split a wide disjunction into 34 clauses linked by 33 names.
The checker groups naming clauses by their Skolemized parent and
reconstructs the clauses with one injective renaming for the entire
group. Each new name must be fresh, have a numeric suffix and occur
in its declaring clause. The writer emits clauses in proof order.
For example, HWV051_5 emits `c406` before `c405`, so `c406` declares
both `def2` and `def3`. One annotation can declare up to 16 predicates,
each on the first emitted conversion clause that uses it. The group
allows up to 128 names with one prefix and 4096 clauses.
Signature checks enforce arity and predicate
use throughout the proof. The checker indexes name introductions once
per certificate, separately from formula occurrences. A split name
must have one declaring step, even if a conflicting annotation omits
the name from its formula. Only authenticated definitions can supply
split atoms to the final conflict.
The integer evaluation steps include the
exact value of `int_m3`. See `tests/atp/atp_inproc_hwv051.sh` for
a bounded search or replay of an existing certificate.

ITP378_1 uses 731 original records for a 70-step proof and ITP319_1
uses 859 for 77 steps with `vq=1`. See `tests/atp/native_tff_itp378.sh` for bound
and name checks and `tests/atp/atp_inproc_itp378.sh` for both searches.

ITP331_1 uses 1608 original records and 16616 nodes for a 213-step
certificate. With goal guessing (`gtg=3`, limit 1) and typed SInE
(`tfa_fsine=1/0/4/0`), 387 of the 912 formulas remain. This changes
the sort-tag assignment. On a source mismatch, replay can reconstruct
that selection from the original input. It requires every cited formula
to survive and match under the same assignment. No proof step supplies
a tag mapping. See `tests/atp/native_tff_itp331.sh` for the two AVATAR
conflicts and refusal controls. The isolated search in
`tests/atp/atp_inproc_itp331.sh` uses `urr_tags=3` and `norm_ineq=1`
and replays the proof it finds. The saved certificate is not compared
byte for byte, since any change to the search order moves it.

A single demodulation can rewrite several different applications of
a unary function. For a unit equation `f(X) = t(X)` in either orientation,
replay substitutes each argument independently and checks the entire
result with one consistent renaming. The fast path requires a
nonrecursive right side, at most 32 sites and a rule of at most 256
nodes. The second ITP375_1 proof rewrites four sort tags in step
`p636`, including two distinct Skolem terms. See
`tests/atp/atp_inproc_itp375.sh` and `tests/atp/native_tff_itp375.sh`.

For `function_definition_unfolding` the writer keeps the original
equation order. The checker tries each side as the head and requires
distinct variable arguments, a nonrecursive body and a matching
full clause. In ITP347_1 steps `p715`, `p703` and `p702` the sort tag
is on the right. A unary definition with at most 256 body nodes
can expand up to 32 sites with one consistent renaming. With
frequency weights, steps `p619`, `p533` and `p534` each expand two
applications to different variables. Other arities still require a
single site. See `tests/atp/atp_inproc_itp347.sh`,
`tests/atp/native_tff_itp347.sh` and
`tests/atp/native_tff_itp347_frequency.sh`.

On an isolated monomorphic arithmetic lane, `kws=9` starts with
frequency weights (`kws=6`) for Knuth-Bendix ordering and assigns
weight one to generated sort tags. This prevents a frequent tag
from making `tag(X)` heavier than a much larger application. The
erasure table identifies those symbols. A user function named
`tag_user` keeps its ordinary weight. The separate maximum-zero
option still runs last. See `tests/atp/atp_inproc_tag_weight.sh`.

With `urr=3`, `urr_sym=1` retries a failed unit-resulting resolution
pivot on an equality with the unit's arguments reversed. Both
equations must have the same equality symbol. Each orientation
uses the same budget and its own variable renaming. A successful
inference still cites the unmodified premises. Without the option,
the resolver keeps its ordinary matching order. The CSR311_1 shape
in `tests/atp/atp_inproc_urr_sym.sh` switches from superposition to
two resolutions. `tests/atp/test_fol_urr_equality.c` checks both
directions of lookup and exhaustion of the budget.

A direct mixed-sort proof can introduce witnesses for a negated
universal goal and close against an instantiated axiom. Replay
checks the fresh witness types and the entire ground substitution,
allows symmetry in disequality clausification and requires a
complementary pair of units at the last resolution. The final
inference must cite the witness unit. Mixed-sort replay requires
lower-case word labels and valid quoted escapes to keep references
unambiguous. See `tests/atp/native_tff_mixed_unit.sh`.

On these lanes, `urr_tags=1` lets unit-resulting resolution (URR)
resolve a positive `tag(X) = tag(Y)` against a ground `a != b` when
the active units prove both `tag(a) = a` and `tag(b) = b`. A universal
fixed-point equation can supply an instance. Both witnesses must be
unconditional and use the same generated tag. Two superposition steps
derive `tag(a) != tag(b)` before resolution. These intermediate clauses
enter the proof only for a successful resolution chain. This option is
off by default and requires URR. It leaves literal selection unchanged.
See `tests/atp/atp_inproc_urr_tags.sh`.

With AVATAR and the Otter loop, `urr_tags=2` also tries newly
derived ground disequalities against active clauses before returning
to the queue. An earlier fixed point from the same URR pass may serve
as a witness if its assumptions are a subset of the disequality's
assumptions. If AVATAR has already named that unit, the witness cites
the original resolution with its own assumptions. Parked clauses and
unrelated proof intermediates cannot supply witnesses. This pass shares
the remaining URR budgets and excludes its own conclusions. For a
guarded equality or disequality derived by superposition, the proof
writer keeps the clausal proof and its component citations if lifting
would remove either tag premise.
The existential fixture in `tests/atp/atp_inproc_urr_tags.sh`
checks both branches with different ground instances of a Skolem
function and rejects a witness from the opposite branch.

Mode `urr_tags=3` also resolves fresh positive ground predicates
against active binary clauses with a negative predicate and a positive
equality. Only a ground equality continues through URR. For example,
`p(t)` and `~p(X) | f(X) = c` give `f(t) = c`. Otter can use
that equation to simplify a later disequality in the same pass.
This resolution cites both parents and inherits both assumption sets.
It shares the budgets and snapshot of mode 2.

An unsplit proof ending in resolution or equality resolution may need a sort-tag
equation as a superposition premise. If restoring the types turns
that premise into a truth constant, the writer keeps the clausal
certificate. Strict replay checks the introduced tag against the
original signature and the erased formulas against their file
citations. A universally quantified truth can also lose the pivot.
The writer keeps the typed form when a true second premise leaves
the first positive ground equation unchanged, including side order.
Equality resolution must cite one plain reflexive disequality. Binary
resolution must cite two complementary unifiable plain units. Both
conclude false. The two 15-record certificates in
`tests/atp/atp_inproc_tag_weight.sh` exercise different rewrite orders.
The prefix `tag_` remains reserved in original names for this checker.

The arithmetic certificate writer quotes user sorts on binders,
Skolem constants and Skolem function signatures. Built-in sorts such
as `$int` keep their normal spelling. `tests/atp/native_tff_quoted.sh`
checks a renamed tree certificate and a read-over-write fixture derived
from SWW676_1.

When a typed proof introduces a constant of a user sort, strict replay
has a separate path for equality with uninterpreted functions. It checks
the original declarations and both sides of each equality. Integer
numerals are allowed. Interpreted arithmetic operations and predicates
are outside this path. Each Skolem constant must be fresh and match the
sort of its named binder. Explicit instantiation requires one ground
term per binder. The order of the binding annotations does not matter.

In the read-over-write fixture, an `arithmetic_lemma` records a chain
of equalities. Replay complements its literals, orients one equation
using coefficient 1 or -1 and checks the printed terms. Each
`congruence` step rewrites one occurrence in a previously unused
hypothesis using the previous equality. The last hypothesis must yield
a disequality between identical terms. Only then can ground resolution
use this clause. This checks the emitted certificate without assuming
any built-in semantics for arrays.

A ground predicate goal over a user sort can instead use a lifted
clausal proof with fresh Boolean guards. Replay treats integer `$less`
as a typed predicate. It checks an implication against its two-literal
clause, recovers the substitution from the unchanged literal and checks
one rewrite by the cited universal equation. Resolution instantiates
the entire clause at the component pivot. If a sort tag lifts to
`$true`, its negative guard must still refer to the same definition
and the remaining literals must use one ground substitution. The final
Boolean conflict uses only cited splits and contradictions.
`tests/atp/atp_inproc_tff_predicate.sh` exercises both proofs and
removes each final citation in turn.

For the two-variable extensionality clause `~R(X,Y) | X = Y`, a
ground fact `R(a,b)` must yield the equation `a = b`. A lifted
sort-tag step citing `$true` preserves the entire ground equation.
Superposition rewrites a single occurrence in a ground disequation.
Equality resolution closes the result only when its two sides are
identical. See `tests/atp/atp_inproc_typed_selector.sh` for the
selector and original-input replay checks.

The in-process clausal solver can lift a TF0 refutation back to typed
TSTP. It constrains variable and Skolem sorts from the input signature,
interprets each sort tag as the identity on that sort, and emits typed
binders and Skolem witness bindings. The lift simplifies equalities made
reflexive by sort-tag erasure and keeps reflexive disequalities already
present in the clausal trace for equality resolution. It keeps the original
untyped refutation if a sort is ambiguous or inconsistent, or if a proof
contains a symbol it cannot recover. FindProof makes the same
reconstruction and includes the
input signature in the proof text; `--typed-proof=0` prints the erased
proof instead. It declares the sorts and symbols that the proof names, not
the whole signature. The in-process proof uses the
signature of the given problem and declares the new witnesses. A sort such as
`'$ki_world'` keeps its quotes in both, since TPTP reserves the bare spelling.

A typed certificate with a one-level mixed signature can use declared
predicate arguments of other sorts while all proof binders and equations
remain integer-valued. This profile checks at most 128 original and 128
proof records. Normalized inequalities must preserve the exact difference
of their two sides under the same binder renaming. A ground weakening may
remove one positive unit. Skolemisation introduces two fresh constants
and lifts one independent universal literal. Parallel demodulation checks
each changed predicate argument in the same equality direction. See
`tests/atp/native_tff_ring_predicates.sh` for SWX100_1 and its controls.

For an untyped AVATAR certificate over a monomorphic typed original,
strict replay can instead reconstruct the erased leaves. The supported
profile requires explicit declarations, ordinary sorts and integer arithmetic.
It accepts a direct input or a typed problem with whole, one-level includes.
Strict original loading requires complete reads of regular files. The root
problem and all included files share 64 MiB with at most 512 includes.
Repeated includes consume this allowance before any duplicate records
are combined. The same budget applies when an erased proof requires the
ordinary recursive include reader. Individual replay profiles may impose
smaller limits. See `tests/atp/native_tff_include_limits.sh`.
An unread or selected include, a nested directive, conflicting records
with the same name, a duplicate within one file or an embedded NUL
rejects the latter path. The checker validates the original signature,
binders and operand sorts before repeating arithmetic normalization and
tag analysis. It compares each file citation with its erased source up to
bound-variable renaming. A generated fixed-point equation must use the tag
for the declared result sort and the same function and arguments on both
sides. The names beginning with `int_` and `tag_` are reserved in this
profile.

The checker replays tuples of up to 32 fresh Skolem symbols in total
against their parents in negation normal form. It checks distributed clauses,
the consequences of cited clausal premises and the component definitions.
Ground arithmetic lemmas require `theory(arithmetic)`. Distinct ground
applications become independent integer constants for the equality-sum
and difference-constraint checks. An evaluation can delete a negated
comparison only if its positive form is valid and the remaining clause
matches up to variable renaming and literal order. The final Boolean
conflict uses only the cited split and contradiction clauses. The checker
abstains on unsupported inputs or steps. The saved SWW602_2 certificate
and mutation controls run with `tests/atp/native_tff_sww.sh`.

For an untagged integer domain, a ground equation introduced as a theory
axiom must evaluate to equal integers on both sides. A cited evaluation
inside an ordinary predicate can replace a closed arithmetic expression
with its exact numeral. It must preserve the predicate, polarity, argument
positions, surrounding symbols and the other literals. The two-inclusion
event calculus case in `tests/atp/atp_inproc_csr311.sh` exercises both
rules, checks the final AVATAR conflict and mutates both the input and proof.

The translation keeps its term and formula nodes in an arena of their own
and frees it once the erased text is written: the clausal search (which
names new numerals) and the proof lift read only the symbol, numeral and
name tables, so the nodes no longer count against the in-process load's
memory cap while the clauses are built. Each erasure frees the previous
problem's arena and with it forgets the arithmetic pass's state that lives
there (its Skolem names, facts and lemmas), so a kernel that solves one
problem after another never reads an earlier problem's freed nodes.

The `GoalWeightedCompletion` strategy takes the same clausified input and
encodes it as unit equations for the completion engine. It first rules out
a one-element interpretation, which the encoding cannot represent with
its distinct truth constants. Above the equation capacity it can apply
SInE. The strategy passes the goal symbols and the search limits to the
engine and writes the encoding and rewrite chain as TSTP with the shared
FindProof proof writer. Its equation-encoding proof retains the erased
signature.

## Many-sorted search

The clausal lanes do not need the tags. With `--tff-guards=2` the erased
text keeps naked variables as they are and names the equality of each
uninterpreted sort by a predicate of its own (`thvm_eq_1`, ...). In process,
all lanes on arithmetic input and every isolated lane search this way. The
TF0 portfolio runs its first lanes on the tagged clauses it shares with the
finite model builder, then the rest this way. The arithmetic sorts are infinite
and share the plain equality. The solver registers these predicates as
equalities (`fol_set_tyeq_range`, `src/fol/_.c`) and knows the result sort
of every function (`fol_set_head_sort`), including Skolem functions, which
take the sort of the position they occur in.

Unifying two arguments of one symbol, or two sides of one equality, always
pairs terms of equal sort. So clauses stay well sorted under resolution and
factoring, and only one inference needs a test: an equation with a bare
variable side, such as `X = a` over a sort of one element, rewrites terms of
its own sort only (`fol_sort_rewrites`). A term whose sort is unknown is not
rewritten, and the search then reports no model. For the same reason, a
clause may drop a disequation or an equation because its domain is
infinite only when its equality is the plain one.

A saturation of such a search is a many-sorted model: every inference that
the sorts leave out joins terms of two sorts, which no ground instance of
the typed clauses contains. The usual conditions apply
([saturation.md](saturation.md)). The output has the status alone, since a
printed saturation would name the internal equalities.

The finite model builder and the instantiation of
[function-free problems](epr.md) read tags or guards instead: both work over
one domain of constants. A proof prints the plain `=`, so the names of the
equalities never reach the output. `tests/atp/atp_inproc_sorted_equality.sh`
runs six searches on problems whose sorts have one, two or infinitely many
elements, replays every proof, and asks one search for the models it can
claim.

## Strict replay, step by step

`THVM_PROOFCHECK_STRICT=1` with the original typed problem first tries the
profiles for particular proof shapes described in this page. If they do
not apply, `tools/atp_cli/pc_tf0_ground.c` checks each record on its own:

- The problem's declarations must agree: a symbol that two included files
  declare must have one type. Its formulas must be well typed. A formula that
  has a Boolean as a term, such as the argument of a symbol, may stand in the
  problem but not in the proof (`tests/atp/native_tff_declarations.sh`).
- A leaf must be a formula of the original problem, up to the names of bound
  variables and arithmetic normalization. An axiom that is an equivalence may
  also be cited as one of its two directions, a conjecture may not.
- A normal form must have the parts of the formula it cites, in any order,
  after `$true` and `$false` are folded away on both sides.
- A clause or an instance must follow from the formula it cites, read
  literal by literal, where an existential variable of that formula is an
  element the clause cannot name. A witness for an existential variable must be a new
  symbol applied to the variables in scope, and only a step of status `esa`
  may introduce one.
- A clause that holds names of the clausification also cites their
  definitions. With the other names written out, the formula or one of the
  definitions must imply it, where a part of the clause that is no literal
  stands for a name. A part with a quantifier inside is left out, so the
  others must do.
- A definition may only name a formula or a term with a new symbol, whose
  arguments include every free variable of what it names.
- A step that folds or unfolds definitions is checked with the definitions
  it cites expanded, also inside each other. The cited equation
  `f(X) = t` counts as one when `X` are distinct variables and `t` has no
  other.
- For any other step the name of the rule is irrelevant. The conclusion must
  follow from the cited clauses (`pc_tf0_step.c`): the checker proposes one
  instance of each clause and requires that unit propagation closes the
  instances with the negated conclusion.
- The conflicts come from congruence closure over exact linear arithmetic
  with integer rounding (`pc_tf0_theory.c`), with products of bounds and case
  splits on absolute values, quotients and remainders. Every number is exact,
  and whatever does not fit a limit is left out. An equation is solved for
  an unknown that is no product, so that its value enters the products it
  is a factor of.
- The last record must be `$false`. A propositional conflict over the names of
  clauses is closed by a SAT solver.

Each check holds in every typed structure that satisfies the parents, so no
sort needs a guard. Work, memory and depth are bounded, and reaching a bound
gives `Unknown`. `THVM_PROOFCHECK_DBG=1` names the first record refused.
`tests/atp/native_tf0_steps.sh` and `tests/atp/native_tf0_ground.sh` replay
small proofs and copies with one line altered, and `bin/test_atp_tff
--arithmetic-facts [FIRST COUNT]` draws random literals that hold in a
structure, which the arithmetic must never refute.

The search works on erased clauses, and `tff_proof_lift`
(`tools/atp_cli/tff_proof.c`) prints its proof as typed records, which this
checker reads. The names that preprocessing gives to formulas and terms
get a type declaration (`tff(proof_definition_N,type,...)`) with the sorts
of what they stand for, and a rational without a finite decimal prints as
`$quotient(1.0,3.0)` in the reals. Each name the clausifier gives a
subformula (`defN`) gets a step of its own before the first clause that
holds it, `introduced(definition,[new_symbols(naming,[defN])])`, and the
clause cites it beside its formula. An untyped proof keeps the short form,
`status(esa)` with `new_symbols(definition,[defN])` on the clause. Where the
lift gives up,
`THVM_ATP_VERBOSE=1` names the line that refused, and the erased proof is
printed instead.

The profiles also compare the form of a step (rule names, bindings, weights)
and refuse some correct derivations that are written in another way. Their
tests set `THVM_PROOFCHECK_STEPS=0`, since the general checker accepts
those. The search no longer prints most of these shapes, so the tests read
saved proofs from `tests/atp/data/replay`, one directory per problem with
its `input` and `proof.p`. Commit `8ca50cafb` printed them, for SWW068_1
with the newer reader of long conjunctions. The proof of ITP267_4 is newer,
and the parent of that commit printed `DAT033_1.prior`.
When a checker refuses a problem it resets the symbol tables it filled, so
the next one starts from the text.

## Why it is sound and complete

This section is about the tags and guards. If the typed problem has a model, reading each `tag_s` as the identity gives
a model of the tagged problem, in which no variable of any sort is a naked
side of a positive equation after clausification; every sort is then
monotonic (an extra element can copy an existing one without falsifying a
clause), so all domains grow to one cardinality and merge into a model of
the erased problem, and a refutation of the erased problem refutes the
typed one. Conversely, in a model of the erased problem the fixed points of
each `tag_s` are closed under every function of sort `s` (the tag axioms)
and hold every witness of a restricted binder, so restricting each tagged
sort to them gives a model of the typed problem: a typed theorem stays a
theorem. The monotonicity check is the paper's basic calculus; reading
polarity on formulas can only count more variables than clausification
would leave, which adds tags but never removes a needed one.

## Arithmetic (TFA)

The arithmetic sorts are sorts like any other, with six additions, after
Vampire's treatment of arithmetic (evaluation of interpreted symbols, theory
normalization, the theory axioms of `Shell/TheoryAxioms.cpp`, and for what
AVATAR hands to an SMT solver, a decision procedure):

1. **Numerals and normal forms.** A numeral is an exact rational in 64 bits
   (a `$real` numeral is a decimal or a fraction, so a rational too); a
   numeral past that range gives up. Before the monotonicity analysis every
   formula is rewritten: `$difference(X,Y)` becomes `$sum(X,$uminus(Y))`;
   `$lesseq`, `$greater` and `$greatereq` become `$less` or its negation
   with the arguments swapped as needed; `$distinct` becomes pairwise
   disequalities; rounding an `$int`, and converting a sort to itself, is
   the identity. Each arithmetic symbol becomes one function or predicate
   per sort (`int_sum`, `rat_less`, `real_product`, ...) and each numeral a
   constant (`int_5`, `int_m2`, `rat_m13_4`, `real_111_20`), all under names
   that avoid the problem's symbols.
2. **Evaluation.** An operation whose arguments are numerals becomes the
   numeral of its value, a comparison of numerals becomes `$true` or
   `$false`, an equation between numerals is decided by their values, and
   the connectives fold the constants away. An axiom that folds to `$true`
   is dropped; a conjecture that folds to `$true` is proved. Division by
   zero and a `$round` of a number halfway between two integers stay
   unevaluated, as uninterpreted terms, since TPTP leaves the first open
   and the second has two readings. A computed value gets a symbol of its
   own. When a lane gives up, its symbols are dropped and their labels
   reused, so its values are dropped with them (`fol_arith_truncate`).
   Otherwise an old value and a new one share a label and are equal
   (`tests/atp/atp_inproc_numeral_labels.sh`).
   A quantifier over a short range of integers goes too, before anything
   else, in a problem whose integers are only variables and numerals
   (`tools/atp_cli/tff_ranges.c`). `! [B: $int] : F` is the conjunction of
   `F` at the values that can falsify it, `? [B: $int] : F` the disjunction
   at those that can satisfy it. When the comparisons of `B` with numerals
   in `F` leave at most 64 values, they take the quantifier's place, the
   outer quantifier first, since its values can bound an inner one. So
   `(~ $less(B,0) & $less(B,3)) => (p(B) <=> q(B))` becomes three
   equivalences and no comparison is left, only constants of a finite
   domain. The hardware problems HWV039_6 to HWV046_6 state every step of a
   bounded model this way. Where a function or a constant has an integer
   value, the quantifier stays: `p(f(c))` needs one instance of it, but
   after an expansion a case for every value of `f(c)`. A formula taken
   apart grows by at most 4,096 literals, a problem to 40,000. The proof
   cites the formula as `theory_normalization`, and the checker takes the
   input formula apart itself and compares the two (`pc_tff_ranged`, and
   `pc_tff_fof_ranged` for a proof in erased form, which reads the whole
   problem this way when the plain reading does not fit). They call the
   same function, so `tests/atp/test_atp_tff.c` compares it with the
   truth values of random formulas. See `tests/atp/atp_inproc_int_ranges.sh`
   for a whole proof.
3. **Normalization.** Every term of an arithmetic sort is put in a
   canonical form, as Vampire's theory normalization and polynomial
   evaluation do: a sum of monomials, each a numeral coefficient times a
   product of atoms (variables and terms whose head is not `$sum`,
   `$uminus` or `$product`), in a fixed order, like monomials collected;
   `$to_rat` and `$to_real` of an integer polynomial distribute over it. An
   equation `s = t` keeps each nonconstant monomial of `s - t` with the
   side that contributes its surviving coefficient, so a definition
   `f(X) = X*X - 2X` stays a rewrite rule for `f(X)`. Its numeral stays
   with the only side that has one, so `f(X) = g(X) - 1` does too. A
   comparison
   `s < t` becomes `N < P`, where `t - s = P - N` with `P` and
   `N` the monomials of positive and of negative coefficient (when all have
   one sign, each stays on the side it came from). Both are divided by the
   gcd of the coefficients. One whose
   difference is a numeral is decided, and so is an integer equation whose
   constant that gcd does not divide. An existential whose body equates its
   variable to a term, `? [X] : (X = t & F)`, or has an equation with `X`
   as a monomial of coefficient 1 or -1 (any nonzero one over `$rat` and
   `$real`) and nowhere else, becomes `F` with the solution for `X`. So a
   conjecture that is a polynomial identity folds to `$true`; an axiom that
   is one stays as written, since the search may use it as a rewrite rule,
   unless commutativity and associativity of `$sum` and `$product` alone
   give it, as the theory axioms below do.
   A side whose polynomial the normal form leaves as it was, written as a
   sum of distinct monomials, keeps its order, so that an axiom and a
   conjecture written alike still match. A product past 256 monomials, or
   a coefficient past 64 bits, leaves its literal as it was.
4. **Decision.** A conjecture that holds in arithmetic, given some of the
   axioms, is proved before the search, as an SMT solver would prove it.
   Its negation is Skolemized, a universal quantifier in it instantiated
   on the terms free of bound variables (those in its own body first, then
   the smallest, up to six a variable and 16 instances), one nesting level
   at a time with the levels sharing 64 instances, and dropped past them (an
   existential inside a universal is dropped too; each is a weakening);
   predicates with a definition `! [Xs] : (p(Xs) <=> F)` among
   the axioms are unfolded, and the other axioms that are universal clauses
   (up to eight per axiom) are instantiated on its terms: a ground clause
   joins when it shares a subterm with the formulas, for two rounds of its
   own (joining one instantiates nothing), then a subterm of a clause that
   holds all of its variables is matched against them, for two rounds, and
   an instance loses its false literals. The conjunction is decided by
   CDCL(T), as an SMT solver decides it:

   - the SAT solver (`src/cdcl/`) has a variable per atom (an equation in
     either orientation as one) and per connective; the formulas occur only
     positively, so a connective's variable implies it (the
     Plaisted-Greenbaum encoding);
   - before the search, the integer bounds that the asserted literals put
     on single atoms are propagated: a disjunct they rule out is negated,
     and a disjunction left with one disjunct, a literal, asserts it;
   - a model of the propositional skeleton gives a case: the literals that
     make each formula true in it, of a disjunction the one of the lowest
     decision level. The case is refuted a prefix at a time, in the order of
     the decision levels (the literals of level 0, then about twice as many
     each time), as the solver's partial assignments would be checked;
   - a refuted prefix is shrunk to a core (runs of literals dropped while
     the rest stay refuted, halving the run down to one literal), whose
     negation the solver learns. When no model is left the conjecture
     becomes `$true`; a model none of whose prefixes is refuted ends the
     decision.

   A case, a conjunction of literals with the equations `x = c` its integer
   bounds imply (`c <= x <= c`), splits on up to three of its disequations
   `p != 0` (`p > 0` or `p < 0`), first those whose `p` its rows force to 0
   (`tv_pick_diseqs`), and is refuted by linear arithmetic with its
   monomials as unknowns (Fourier-Motzkin elimination), after adding the
   products of pairs of its inequalities, of its equations and atoms, and
   the squares of its atoms, those whose nonlinear monomials all occur in
   its rows (up to 256), and the squares of the sums and differences of two
   atoms it multiplies, with integer cuts (`p > 0` is `p >= 1`, and the gcd
   of the coefficients divides the constant). When that fails it is tried
   again with up to 32 products some of whose nonlinear monomials occur in
   its rows, the others new, as `(b2 + 1)` times one equation and `(b1 + 1)`
   times another cancel each other's new monomials when two cross
   multiplications are compared. A case with nonlinear monomials that still
   stands gets products of degree 3: its inequalities in pairs, those of
   degree 1 also in triples and times the squares of its atoms, and its
   equations times its atoms and pairs of atoms (up to 1024). The phase one
   of a floating-point simplex looks for a combination of the rows and
   these products, nonnegative on the inequalities, whose monomials cancel
   and whose constant is negative, or zero with a strict row in it
   (`tv_prod3`): `a, b, c > 1` refute `abc + 2 <= a + b + c` through
   `(a - 1)(b - 1)(c - 1) >= 0` and the products of pairs. Products of
   four or more inequalities of degree 1, up to the case's degree, join
   while they take at most half the candidates (Handelman's representation
   of a polynomial positive on a polyhedron): `a, b, c > 0` refute
   `(a + b + c)^4 < abc (a + b + c)`. The simplex
   only chooses the products; Fourier-Motzkin elimination then refutes the
   case exactly from the ones its combination uses, so rounding can lose a
   refutation but never make one. When that is not enough either, each
   sign (positive, zero, negative) of up to three atoms of its nonlinear
   monomials that nothing bounds is a case too, so that `q = 0` gives
   `q b = 0` and `q > 0` gives `(q - 1)(b - 1) >= 0`. The atoms whose sign
   the products of pairs force come first, each found with the signs
   before it assumed (`tv_split_atoms`): `q (x - a) = 1` and `x > a` force
   `q > 0`, which with `m >= q (b - a)` and `b > a` forces `m > 0`. A real
   quotient `q = $quotient(x, y)` gets its definition `q y = x` when the
   case refutes `y = 0` and, through the same sign cases, `y <= 0` or
   `y >= 0` (a quotient whose denominator's sign needs another quotient's
   definition is tried again after the others). An integer `x` and
   `$to_rat(x)` are one unknown, since `$to_rat` is an order embedding.
   The caps (models, products, monomials, rows, two seconds) only leave a
   conjecture undecided.

   When that fails, a second, wider pass runs, for the instances syntactic
   matching misses (what Vampire's unification with abstraction and theory
   instantiation reach in the search):

   - a predicate head from the negated conjecture can still trigger an
     axiom instance after its definition is unfolded. The head helps
     choose the instance, while the proof uses the unfolded formulas;
   - a subterm of a clause that holds only some of its variables is a
     pattern too, and matching is modulo arithmetic: where the pattern has
     a sum, a product, a negation or a numeral, or a variable already
     bound, and the term differs, the equation of the two is set aside,
     then solved for its one unbound variable when that has a coefficient
     of 1 or -1 (any nonzero one over `$rat` and `$real`) and occurs in no
     other atom. One left with no unbound variable must hold as written or
     be a multiple of an equation of the negated conjecture;
   - an axiom with an existential quantifier, which the first pass skips,
     is Skolemized (each existential variable becomes a fresh symbol of its
     sort over the universal variables in scope), and before the first
     round a literal of one of its clauses that holds all of the clause's
     variables is matched against each literal of the negated conjecture
     of the other sign (an equation either way round);
   - a variable no pattern binds is bound by another pattern of the clause
     and by matching one of the clause's literals against a literal of the
     negated conjecture of the other sign, and it also ranges over 0, 1
     and the six smallest terms of its sort in the conjecture, its Skolem
     constants included (20000 matches in all), so a quotient of 1 or a
     remainder of 0 is found when nothing names it;
   - the seeded instances come first, and a clause yields at most a
     quarter of the 96 instances, so one clause cannot fill them;
   - each case first takes up to 16 of its equations as substitutions (an
     arithmetic one solved for its largest atom with a unit coefficient that
     occurs in no other monomial, another one rewriting its larger side into
     the smaller), with canonical forms after each, and counts its atoms and
     monomials afresh.

   It has the same caps, with two seconds of processor time of its own.

   Every slice of a schedule translates the problem again. The decision
   reads only the text the translation reads, so the first slice that
   fails on a conjecture writes a hash of that text and the conjecture's
   name to a file the schedule makes (`FINDPROOF_TV_MEMO`, removed when
   the schedule ends), and a later slice that hashes to a recorded key
   skips the decision. A decided conjecture is never recorded.
5. **Theory axioms.** A sort that keeps an arithmetic operation after
   evaluation is a theory sort and gets a fixed set of axioms, chosen by
   the symbols the problem uses:

   | Symbols used | Axioms |
   | --- | --- |
   | any operation | `$less` irreflexive, transitive and total; `$sum` commutative and associative with unit 0 and inverse `$uminus`; `$uminus` of a sum and of `$uminus`; `X < Y => X + Z < Y + Z`; `X < Y \| Y < X + 1` |
   | sort `$int` | `~ (X < Y & Y < X + 1)` (no integer between `X` and `X + 1`) |
   | `$product` or any division | commutative and associative with unit 1 and zero 0, distributive over `$sum`, cancellation by a nonzero factor |
   | `$quotient` | `Y != 0 => $quotient(X,Y) * Y = X`, `X != 0 => 1 / X != 0` |
   | `$quotient_e`, `_t`, `_f` and `$remainder_e`, `_t`, `_f` | `Y != 0 => X = Y * q(X,Y) + r(X,Y)` for each pair used; for `_e`, `0 <= r < \|Y\|` |
   | `$floor`, `$ceiling`, `$truncate` | the two inequalities that pin each to its integer |

   The first row comes whatever operation the sort keeps, a comparison
   alone included: without the group the order would have a least
   element, and `? [X: $rat] : $less(X,-13/4)` would not follow.

   Facts about the sort's numerals come with them: the numerals the
   formulas hold, 0, 1 and their negations, in increasing order (`n_i <
   n_(i+1)`), the successor `n + 1` of each that has one among them, the
   negation of each positive one, and, for up to 16 numerals, every sum
   (and, with `$product`, every product) of two of them whose value is
   among them. A sort that keeps only numerals and uninterpreted symbols
   needs no axioms and is translated as an ordinary sort.

6. **Arithmetic in the search.** Evaluation and normalization see only the
   input; the clauses the search derives get the same treatment from
   `src/fol/arith.c`, Vampire's `InterpretedEvaluation`,
   `PolynomialEvaluation` and `GaussianVariableElimination`. The front end
   registers the labels of the erased numerals and arithmetic symbols
   (`tff_arith_attach` in `tools/atp_cli/tff_erase.c`, run by `tp_fof_load`
   once the clause set is interned) and lends the engine its evaluator
   (`ta_eval`, `ta_decide`) and its namer for numerals and symbols the
   clause set lacks, printed fresh against the problem's names. Forward
   simplification (`cnf_consider` in `src/fol/sat.c`, and an input clause
   when it is first given) then, until nothing changes:
   - replaces an operation on numerals by the numeral of its value, and
     drops 0 from a sum and 1 from a product (a product with 0 is 0,
     `$uminus($uminus(x))` is `x`): an `evaluation` step;
   - reads both sides of an equation or comparison as polynomials over the
     non-arithmetic subterms (monomials collected, products distributed, up
     to 24 monomials of degree 6), and decides a literal whose sides differ
     by a numeral, or an integer equation whose constant the gcd of its
     coefficients does not divide: a true literal makes the clause a
     tautology, which is deleted, and a false one is dropped (an
     `evaluation` step);
   - drops the positive equations `X = t_1`, ..., `X = t_n` when the
     variable `X` occurs nowhere else in the clause (in no `t_i` either): no
     `n` values cover an infinite domain, so `X = a | X = b` is false (an
     `evaluation` step, Vampire's instantiation of `X` with fresh numerals);
     and likewise drops the comparisons and positive equations that hold
     `X` only as a linear monomial (`2X + f(Y) < a`, never under another
     symbol) when they all fail as `X` grows, or all as it shrinks, and no
     other literal holds `X`: the domain has no bound in either direction,
     so `~int_less(sk0,int_sum(X,sk1))` is false, as ALASCA's variable
     elimination finds (Vampire, `Inferences/ALASCA/VariableElimination.cpp`).
     ARI603_1 of TPTP ends in that clause; `X < a | b < X` bounds `X` from
     both sides and stays;
   - turns `X != t | C`, where `X - t` solves to `X = s` with `X` nowhere
     in `s` (over `$int` the coefficient of `X` must divide every other
     coefficient, so `2X + 3 != 53` solves to `X = 25`), into `C[X := s]`:
     a `gaussian_variable_elimination` step. A lane in Vampire's input order
     (`vorder=2`) takes `X != t` with `X` of any sort, with `t` as it is
     written (`Inferences/GaussianVariableElimination.cpp`; the proof calls
     that `equality_resolution`), and under `gve=2` one step eliminates
     until no variable is left to (`Inferences/LfpRule.hpp`).

   Vampire's strategy option `thf=on` enables theory flattening in
   monomorphic arithmetic lanes (`cfg:theory_flattening=1`). The default
   is off. At each boundary between interpreted and uninterpreted terms,
   `src/fol/theory_flatten.c` replaces the child by a fresh variable and
   adds a negative equality. For example, `$less(a,b)` becomes
   `$less(X,Y) | a != X | b != Y`. Numerals stay in place, and an
   equality with a numeral retains both direct children. Nested guards
   follow their parent in argument order. If either the variable or
   literal limit prevents a complete rewrite, the original stays intact.
   This approximates Vampire's `Shell/TheoryFlattening.cpp` because
   native preprocessing retains input order and uses its own arithmetic
   signature.

   The proof cites the original clause before any inequality
   normalization. With `gve=1`, passive flattened clauses reach the
   given loop before destructive equality resolution can remove the
   guards. Each substitution gets a separate proof step. Strict replay
   checks the fresh variables, signed guards and resulting substitutions
   in both typed integer and sort-erased clauses. When inequality
   normalization follows flattening, a positive comparison reverses
   its operands and can change the printed variable numbering. Replay
   checks one renaming across the comparison, guards and side literals.
   A negated integer comparison also requires the exact unit offset. See
   `tests/atp/atp_inproc_theory_flattening.sh`,
   `tests/atp/native_tff_flatten.sh` and
   `tests/atp/native_tff_erased_flatten.sh`.

   An explicit lane can select Gaussian variable elimination independently
   of polynomial evaluation. Omission or `gve=0` keeps native immediate
   simplification. The strategy decoder maps Vampire's `force` to
   `gve=1` for the same behavior, `cautious` to `gve=2` and `off` to
   `gve=3`. Both enabled modes are approximate mappings because the
   native polynomial solver and the timing of inferences can differ.

   Cautious mode generates a consequence after activation. It keeps
   the original whenever substitution changes any surviving literal.
   Otherwise it can retire the original once the new clause enters
   the queue with the same assumptions. This follows the redundancy
   test in Vampire's `Inferences/GaussianVariableElimination.cpp:51-81`.
   With elimination off, resolution can still instantiate the clause.
   Strict evaluation can then delete a ground disequality whose sides
   have identical integer polynomials, keeping the surviving literals
   unchanged. See `tests/atp/atp_inproc_gve.sh` for all three paths.

   A clause that backward demodulation rewrites goes through the same
   evaluation (`cnf_demod_arith`), as Vampire passes a backward-simplified
   clause to forward simplification again: once `u(2,X) = X^4` rewrites
   `u(2,2)`, the numeral product it leaves is evaluated.

   An isolated lane can select polynomial evaluation with
   `THVM_TPTP_LANE=cfg:ev=1,...` or `cfg:ev=2,...`. The normalizer
   orders sums and monomials, collects like terms, and distributes
   a numeral factor over a sum. Products of two general sums retain
   the normalized sums as factors. Mode 1 (`force`) simplifies input
   clauses, generated conclusions and backward demodulation conclusions.
   In Discount selection, force mode also evaluates the result of
   forward demodulation before activation. A changed clause cites the
   final rewrite, including when evaluation produces the empty clause.
   Run `tests/atp/atp_inproc_swc482.sh` with the in-process solver,
   FindProof and SWC482_1.p to check both orderings against the original.
   Mode 2 (`cautious`) generates a normalized version of the given
   clause. It retires the original when every changed literal is
   smaller and a replacement under the same assumptions is admitted.
   Proofs record these steps as `polynomial_evaluation`. In cautious
   mode a positive ground unit `$less(t,t)` over integers can also
   close a branch after rewriting or splitting. The `evaluation`
   step cites the rewritten clause and keeps its assumptions. The
   interpreted predicate supplies the sort even with other sorts in
   the input. See `tests/atp/atp_inproc_cautious_less.sh` for direct
   replay and attribution controls. Mode 3 (`ev=3`) applies the same
   cautious policy only to literals with an arithmetic reduction, such
   as collecting like terms, folding constants or distributing a numeric
   factor. Sorting sums or products alone leaves the literal untouched.
   This keeps an input rewrite such as `$sum(a,1) = k` available when a
   later resolution produces `marked($sum(a,1))`. Mode 0 (`simple`) is
   the default.

   A lane that follows Vampire (`vorder=2`) writes the result as Vampire
   does, because the order of the summands decides which rewrites apply
   (`src/fol/polynf.c`):

   - Summands and factors stand by age: the monomial built first in the
     lane stands first, so `a + b` becomes `b + a` once `b` was read
     before `a`. Factors that are applications come before variables, and
     variables before sums. A numeral has no place of its own: in
     `$sum(X,-1)` it stands last when `X` was seen first.
   - Each of `$int`, `$rat` and `$real` counts its own ages, and a term gets
     one only where a number stands. So the front end tells the engine which
     arguments and values of every symbol are numbers
     (`fol_set_number_sorts`), also in a lane without sorts.
   - A monomial with the coefficient `c` is the one-place symbol
     "c times" applied to it (Vampire's `linMul`). Commutativity of the
     product cannot turn it round, which kept SWW676_1 in an endless
     exchange of evaluation and rewriting. The symbol ranks above every
     symbol of the problem and below negation. Proofs print it as the
     product `$product(c,t)`.
   - Under `ev=1` the normal form comes before the literals it decides.
     The results of `canc` and `gve` are written the same way.
   - A lone number next to a changed argument counts as a change, so
     `ev=2` also rewrites `r(a, a + b)` when only the order differs, as
     Vampire's rule does.

   Every other lane keeps the fixed order: the constant first, then by
   degree and atoms, and a coefficient as `$product(c,t)`.

   The isolated lane setting `canc=1` cancels equal factors across both
   sides of a comparison after evaluation. It keeps separate summands,
   pairs like monomials by coefficient, and chooses the residual side
   using exact numeric precedence. In `canc=2` the prover generates the
   simplified clause at activation. It retires the original only if every
   changed literal decreases and the child survives under the same branch
   assumptions. The default `canc=0` disables both paths. The implementation
   follows Vampire 5.0.1 `Inferences/Cancellation.cpp` and uses the native
   term order. It declines unsupported factors, arithmetic overflow and
   input exceeding the polynomial size bounds. Ground integer replay checks
   that the same nonzero polynomial disappeared on each side and that
   the signs and other literals survive. See
   `tests/atp/atp_inproc_cancellation.sh`.

   For an integer-only lane with `ev=1`, the opt-in setting
   `ev_offset=1` cancels numeric offsets in positive unit equations
   after both sides have reached polynomial normal form. It rewrites
   `c + f(X) = d + t(X)` as `f(X) = (d-c) + t(X)` to expose the
   function application for demodulation. A zero offset disappears.
   The checker computes the difference independently, matches both
   remaining terms under one binder renaming and allows either equation
   orientation. See `tests/atp/native_tff_offset.sh` for arithmetic and
   scope controls. `tests/atp/atp_inproc_swc448.sh` compares the ordinary
   and disabled lanes and replays a fresh enabled proof.

   The separate `ev_offset=2` mode exposes a predecessor in a positive
   unit equation between integer constants. After normalization it
   writes `1 + a = b` or `b = 1 + a` as `-1 + b = a`. This lets
   superposition match the argument of a recurrence such as
   `fact(n) = n * fact(n - 1)`. The negative offset prevents a reverse
   rewrite. The mode requires `ev=1` and an integer-only lane.

   For erased first-order proofs, replay checks the signed polynomial
   difference of the two sides up to sign, comparing arguments of
   uninterpreted functions by polynomial identity. The other literals
   and branch guards must be unchanged. Ground constant substitutions
   use the cited unit equations before folding named subterms. A
   product identity can expand up to five cited ground equations,
   rejecting circular expansions. An integer bound can use the unit
   gap of a strict comparison and up to two signed equations to
   derive a negative constant. `tests/atp/atp_inproc_sww642.sh` checks
   these steps against the original factorial problem.

   In integer-only force mode, a ground unit `$less(t,t)` evaluates
   to false even when the head of `t` is uninterpreted. Its negation
   is a tautology. Strict replay checks structural identity of both
   operands before closing the unit. When normalizing a ground instance,
   it can also remove the positive comparison and must account for each
   remaining literal in order. See `tests/atp/atp_inproc_irreflexive.sh`.

   With `tfa_descent=1`, a monomorphic arithmetic lane can select premises
   before sort erasure. For a measure `m` in the goal, an equation
   `m(f(...,X,...)) = m(X) - k` with a positive integer `k` adds `f`
   to the goal vocabulary. The equivalent sum with a negative constant
   also qualifies. The filter keeps hypotheses and formulas with no
   other user symbols. All original formulas undergo type checking.
   Without a match, or with the default `tfa_descent=0`, this filter
   leaves the input intact. A pruned search may prove a refutation but
   cannot report satisfiability. This selector runs separately from SInE.

   The DAT043_1 test in `tests/atp/atp_inproc_descent.sh` derives three
   successive lower bounds from a membership law and a decrement equation.
   Mixed integer replay binds the conjecture and cited axioms by source,
   name, role and complete typed formula. Two included axiom files use
   the same names. A matching formula must be unique. This path accepts
   only whole, one-level includes and validates the fresh witnesses,
   conjunctive normal form steps, sorted unifiers, equality replacements
   and guarded integer offsets. Component variables must be disjoint when
   expanding an AVATAR split. The final conflict is checked from the
   cited split and contradiction clauses. The separate erased integer
   decrement controls are in `tests/atp/native_tff_decrement.sh`.

   Erased typed proofs can cite quoted original record names containing
   hyphens. The checker compares the full record name and the reconstructed
   formula. The regression `tests/atp/native_tff_quoted_source.sh` checks
   that a citation with a hyphen remains distinct from an underscore name.

   For an isolated non-arithmetic TF0 lane, `tf0_projection=1` extends
   the goal vocabulary with projections of its constructors. A positive
   unit `p(c(X,Y)) = X` in either orientation adds `p` if `c` occurs in
   the goal or a hypothesis. The arguments of `c` must be variables.
   The filter keeps formulas whose user symbols all belong to this set.
   It leaves the input intact if no such projection exists. All formulas
   still undergo type checking, and a pruned lane cannot certify a model.
   This option is separate from SInE and off by default. See
   `tests/atp/atp_inproc_tf0_projection.sh`.

   `THVM_TPTP_LANE=cfg:tfa_fsine=1/2/0/0,...` applies SInE premise
   selection before sort erasure on an isolated typed lane.
   This covers TF0, monomorphic arithmetic and non-arithmetic TF1,
   including TX1. For polymorphic input the reader checks every
   formula and retains each selected formula with its generated
   definitions. A nested `$ite` or `$let` does not consume extra
   selection levels. Polymorphic arithmetic and arithmetic-only
   transforms on TF1 remain unsupported by this option.
   See `tests/atp/atp_inproc_tf1_fsine.sh`.

   Strict erased replay for non-arithmetic TX1 with single nullary
   `$let` bindings reconstructs the complete source in its original
   order, including filtered premises. Each cited ground helper must
   match a regenerated definition with the same fresh symbol and both
   branches of any conditional. Only original formulas can appear in
   `file` citations. Ground equality conflicts are checked by closing
   the complements of their literals under congruence. Replay still
   requires checked component assumptions and a final contradiction.
   `tests/atp/native_tx1_erased.sh` takes the checker and the TPTP root,
   and replays a saved proof of ITP267_4 against its full input.

   The fields give tolerance, depth,
   generality and a required zero for include filtering because the
   reader has flattened includes. The default `tfa_fsine=0` leaves
   all records in place. Use only one premise selector per lane.
   The reader type-checks all records, then recomputes the sorts
   used by the retained formulas. This can make the integer rules
   available. A model of a pruned subset cannot certify the input.
   When the lane also sets `gtg`, goal guessing seeds typed SInE
   before erasure. The top-level tests see the original quantifiers.
   The symbol test counts a user function once per formula, excluding
   predicates, built-ins and generated symbols. The default `gtgl` is
   one. Zero disables only the symbol test. With guessing enabled,
   hypotheses are candidates unless guessed. This changes selection
   without changing the original roles for proof replay. The clausal
   search still applies its own goal weights to the retained input.
   See `tests/atp/atp_inproc_tfa_gtg.sh`.

   The regression `tests/atp/atp_inproc_tfa_fsine.sh` takes the
   in-process solver, checker and optionally the path to SWW662_2.p
   from the TPTP v10.0.0 problem library.
   The regression `tests/atp/atp_inproc_tf0_fsine.sh` checks pruning,
   strict replay against the original TF0 input, and refusal to report
   a model of only the selected premises as a model of that input.

   In simple evaluation (`ev=0`), the opt-in `ev_keep=1` retains
   non-ground positive unit equations that arithmetic proves true
   during saturation. A syntactically reflexive equality still goes.
   This allows derived identities such as `-(X + -Y) = -X + Y` to
   rewrite arguments of uninterpreted functions and predicates.
   Ground arithmetic, negative literals and disjunctions keep their
   ordinary simplification. The default `ev_keep=0` discards derived
   polynomial identities. Malformed explicit lane settings are rejected
   before any arithmetic decision pass.

   The regression `tests/atp/atp_inproc_ev_keep.sh` checks the same
   critical pair with and without retention. Replay recovers the target
   substitution from the untouched equality side. Each target variable
   retains a distinct conclusion variable, except for at most one
   ground image. The other side must change by a single instance of
   the source equality. A subsequent demodulation can rewrite below
   a ground predicate with its name, arity and sign unchanged.

   Set `tfa_simple=1` in an isolated monomorphic arithmetic lane to
   preserve nested differences for rewriting. Loading still translates
   subtraction to addition of a negative and folds ground terms. It skips
   input polynomial collection and the arithmetic decision pass that uses
   those polynomials. The default `tfa_simple=0` retains both. The `ev`
   setting controls subsequent evaluation during saturation independently.

   In `tests/atp/atp_inproc_tfa_simple.sh` the equation `b-a=k` rewrites
   the inner difference in `marked(a-(b-a))`. The typed checker requires
   both component assumptions on the rewritten literal. A positive
   singleton split must cite its defining equivalence and the matching
   parent unit. For an erased proof with direct file leaves the checker
   can reconstruct the entire input under simple evaluation. All file
   leaves must match one reconstruction, including normalization claims.

   For an erased proof over a single real domain the checker reconstructs
   the real signature from the normalized typed input. It uses exact
   rational coefficients and keeps the printed `real_` names separate
   from declarations and fresh symbols. The universal axiom
   `~real_less(X,X)` expresses irreflexivity. A ground
   `arithmetic_tautology` can transfer strict positivity between a term
   and its product by a positive coefficient. Both comparisons must
   use zero and the same term, with opposite polarities. The guard
   `tests/atp/native_tff_real_bounds.sh` checks the reduced fraction
   against the original decimals and rejects altered sources, signs,
   names, and rule attribution. Integer laws stay outside this profile.

   An isolated lane can set `int_bijection=1` to omit the tag for a
   user sort in bijection with the integers. This requires an active
   integer operation, no rational or real sorts in use, and both
   universal axioms `unpack(pack(I)) = I` and `pack(unpack(X)) = X`.
   Both equations must use the same unary functions with opposite
   signatures. Either equation can be reversed. Under premise selection
   both axioms must survive. Their inverses let the user sort share the
   integer domain. The other sorts still undergo monotonicity analysis.

   With `int_bijection=2` the solver also follows chains of these
   bijections. Each pair of inverse laws contributes one undirected
   edge between sorts. Starting at `$int`, the solver visits each
   reachable sort once and omits its tag. A disconnected cycle of
   inverses cannot establish the size of its sorts. In the chain
   fixture, `crate` reaches the integers through `box` while the
   unrelated `label` sort keeps its tag.

   With `int_bijection=3` a universal growth equation can also
   establish that a sort is infinite. For example, SWW648_2 has
   `length(A,cons(A,E,X)) = $sum(1,length(A,X))`. Fixing the other
   variables and iterating the constructor yields infinitely many
   distinct lengths. The rank must return an integer and use the same
   parameter variables on both sides. The last argument changes from
   a variable to a term of the same sort ending in that variable. The
   increment must be a nonzero integer literal. The solver searches
   only through universal quantifiers and conjunctions in axioms.
   It propagates the result through the same bijections as mode 2.

   To see why the domain can be shared, take a countable elementary
   submodel containing every integer. The integer interpretation is
   unchanged and each infinite sort is now countably infinite. Each
   can be renamed onto the integer domain. Finite sorts still need
   the usual monotonicity check.

   For strict replay the checker can reconstruct this erasure from
   the original typed problem. It checks all cited formulas under a
   single assignment of tags. Any inverse or growth equation needed to
   remove a tag must be present in the input even when the resolution
   steps omit it. See `tests/atp/atp_inproc_int_bijection.sh` and
   `tests/atp/atp_inproc_int_growth.sh`.

   SWW628_2 uses `int_bijection=3,tfa_simple=1`. The length recurrence
   establishes an infinite list domain and two inverse equations transfer
   this property between `uni` and `list_elt`. Replay checks the full
   input or the depth-two SInE selection under simple evaluation. The
   55-record proofs close by binary resolution without split names. The
   checker requires two cited plain unit clauses with opposite signs.
   It standardizes variables apart and unifies the entire atoms before
   accepting the empty clause. See `tests/atp/atp_inproc_sww628.sh` and
   `tests/atp/native_tff_sww628.sh`.

   Set `THVM_TPTP_LANE=cfg:bound_res=1,...` to enable integer bound
   resolution. When a ground comparison on a term contradicts the
   guard of a two-literal clause at that term, the solver can derive
   the other literal. For example, `1 < c` rules out `c < 0` and
   activates a division bound guarded by `X >= 0`. The proof cites
   an arithmetic tautology and two resolutions. Replay substitutes the
   same ground term at every occurrence of the variable. Theory
   instantiation retains its separate numeral requirement.
   The rule requires an integer-only lane with binary resolution.
   It examines up to 256 recent active clauses and tries up to 16
   matches per activation. See `tests/atp/atp_inproc_bound_res.sh`.

   Set `bound_res=2` in a pure real lane to instantiate an endpoint.
   From `~(a<X) | b<X | C` it derives `~(a<b) | C` by taking `X=b`.
   Reflect both comparisons for an upper bound. The variable must occur
   only as the same bare argument of both comparisons. On activation
   the rule tries one pair in clauses of up to 32 literals and keeps
   the source. It needs no generated order axioms. The default is off.

   For `theory_instantiation` the checker substitutes into the cited
   clause and drops only the false self-comparison. It verifies all
   surviving literals, including AVATAR assumptions. An `evaluation`
   step can drop a bound on an isolated variable because the reals are
   unbounded in both directions. Direct typed clauses retain their real
   sorts during projection. Ground conflicts can use complementarity
   or asymmetry of the strict order. See
   `tests/atp/atp_inproc_real_bounds.sh` for both proof formats.

   For scaled real bounds, `bound_res=3` looks for a positive goal
   tolerance `t` and a comparison of `k*A` with `t + k*B` for the
   same positive rational `k`. It instantiates the original bound
   with `t/k`. The positivity of this value follows from an arithmetic
   tautology and resolution. A unit factor reuses the original premise.
   Two rounds of resolution link the axiom's witness to the negated
   goal. The search examines the first 256 clauses, considers inputs
   with at most eight literals, and caps each round at 16 matching
   guards and the final join at 16 conclusions. This option requires
   binary resolution and a pure real problem.

   The checker derives the allowed numeric constants and reciprocals
   from the normalized original. It verifies a ground arithmetic lemma
   by negating two to four strict comparisons and eliminating up to
   eight ground terms by positive linear combinations. All literals
   must contribute to the contradiction. A zero constant proves a
   contradiction only when at least one contributing bound is strict.
   Exact rational overflow leaves the step unverified.

   Typed proofs may declare real constants and unary real witness
   functions. Each declaration belongs to one Skolemization step.
   Its bind annotation must name the variable and the enclosing
   universal argument in scope. Replay checks the resulting formula
   against its parent. Ground factoring can contract identical signed
   literals in a cited resolvent. See
   `tests/atp/atp_inproc_real_scale.sh` for the scaled, unit and zero
   cases and changes to the factors, witnesses and original file.

   The quantified power fixture in `tests/atp/data/tfa/native_replay/sww-power`
   reconstructs five formulas from the SWW662_2 proof. The checker
   verifies the shift from `X - 1 <= T` to `X <= T + 1` under the same
   guard and upper bound. It expands the equivalence defining the power
   predicate into negation normal form and checks that the existential
   witness is a fresh unary integer function of the outer variable.
   The universal variable in the other arm is independent. A clause can
   omit unused universal binders and exchange its two literals.

   Proof traversal can visit a theory lemma before the witness appears
   in its Skolem step. A pending integer declaration is available for
   type checking that lemma and its single-parent permutations only.
   Every such symbol still requires a checked introduction. The
   negative controls are in `tests/atp/native_tff_skolem_function.sh`
   and `tests/atp/native_tff_quant_bound.sh`.

   The NUM860_1 certificate uses three outer integer variables. Replay
   checks each argument of the fresh ternary witness in binder order
   and lifts the independent universal from the other arm. Negating
   the conjecture's predicate equivalence introduces three distinct
   constants and gives the two exclusive cases. Every distributed
   clause must match under one consistent renaming of its binders.

   The small-clause checker handles up to six literals and four
   integer variables. It substitutes into both parents, rechecks
   the complete complementary resolution pivot, retains the
   other literals, and checks their multiplicities under one bijection.
   A guarded binary projection can replace a single subterm, carrying
   its side condition into the result. Ground evaluation can delete
   a false strict comparison between identical terms. A mixed order
   lemma can use up to two disequalities. Negating the clause must
   yield a closed path through all two to four edges, including at
   least one strict edge. Endpoints must match exactly. See
   `tests/atp/native_tff_num860.sh` and `tests/atp/atp_inproc_add.sh`.

   For a monomorphic input with additional declared sorts, strict
   replay checks the declarations, bound variables and types of every
   input formula before matching proof leaves. Only integer formulas
   can be cited. The conjecture must be supported. An unused axiom
   still reserves its symbols, so an integer witness cannot take the
   name of an existing function with a different signature. See
   `tests/atp/native_tff_mixed_original.sh`.

   The predicate may appear on either side of the defining
   equivalence. The checker preserves both disjunct positions and the
   order of the quotient bounds supplied by the input. The original
   SWW662_2 order is exercised by `tests/atp/native_tff_power_order.sh`.

   Superposition of a unit equation into a guarded equation may
   specialize one target variable to an integer numeral. Replay
   reconstructs the substitution from all guards and the unchanged
   left side, checks a bijection on the remaining variables and
   verifies a single rewrite on the right. A separate evaluation
   can remove a comparison proved false by exact integer arithmetic.
   The proof in `tests/atp/native_tff_guard_specialization.sh` uses
   this sequence to derive the successor law from `power_sum` and
   `power_1`.

   An isolated clausal lane can enable constrained unit resolution with
   `THVM_TPTP_LANE=cfg:uwa_unit=1,...`. The default is off. Two opposite
   integer `$less` units can leave a single disequality when exactly one
   argument differs. One comparison must be ground. The other may be
   ground or repeat a single universally quantified variable. For example,
   `1 < k` and `forall X. ~(X < X)` give `1 != k`. At least one mismatched
   term must have an interpreted head and two numerals are excluded.
   The conclusion inherits the union of the premises' assumptions.
   Disabling binary resolution also disables this rule.

   Strict replay checks both cited units, the diagonal substitution when
   present and the entire disequality. Subsequent ground resolution may
   match an equality pivot in either orientation. All surviving literals
   must still match in order and multiplicity. See
   `tests/atp/atp_inproc_uwa_unit.sh`. This is a subset of Vampire's
   unification with abstraction. The strategy decoder still reports
   `uwa` as unsupported.

   A separate opt-in setting, `THVM_TPTP_LANE=cfg:uwa_sup=1,...`,
   enables constrained superposition for ordered, integer-only typed
   lanes with superposition enabled. Both positive equations must
   have eligible sides with the same uninterpreted application head.
   One must be a ground unit. The other may have side literals.
   The prover matches all but one argument and carries the remaining
   pair as a disequality. It excludes two numerals, two uninterpreted
   heads and nested clashes under matching heads. The conclusion
   inherits both sets of assumptions. Gaussian elimination can then
   remove a variable from the new constraint. See
   `tests/atp/atp_inproc_uwa_sup.sh` for the live proof and controls.

   The native checker verifies `constrained_superposition` at a
   common uninterpreted application root. One cited premise must be a
   ground positive unit equation or a checked AVATAR component with
   that equation and its negative guard. In the latter case the same
   guard must survive in the conclusion, through Gaussian elimination
   and on subsequent splits. A conditional split expands newly cited
   positive names and retains inherited guards of either sign.

   After elimination, evaluation can reorient a positive equality
   while folding signed numerals. A demodulation with the universal
   commutativity equation for integer addition swaps one occurrence
   per step. Replay matches the unchanged signed literals as a
   multiset, including the guard. The reduced sequence is in
   `tests/atp/native_tff_guard_demod.sh`.

   Matching arguments determine the substitution in the other premise.
   One immediate clash with an interpreted head becomes a disequality.
   The checker requires the rewritten
   equation, the disequality and every instantiated side literal with
   its original polarity and multiplicity. It allows one remaining
   integer binder in the result. A single universally quantified clause
   may reorder its binders during clausification if matching the entire
   body establishes a sort-preserving bijection.

   A normalized ground disjunction may shift a comparison by equal
   amounts on both sides. Replay checks each literal at its original
   position and preserves the other atoms. A direct file citation may
   print unary minus on an integer numeral as a signed numeral.
   The reduced SWW662_2 certificate in `tests/atp/native_tff_uwa.sh`
   uses both constrained inferences and Gaussian elimination in the
   derivation of the empty clause.

   An isolated clausal lane can opt into theory instantiation with
   `THVM_TPTP_LANE=cfg:thi=2,...`. The prover negates the selected pure
   linear arithmetic literals of a given clause, then attempts to solve
   them by bounded Fourier-Motzkin elimination and back substitution.
   It substitutes a checked solution into the clause and drops the now
   false literals, recording a `theory_instantiation` step. For example,
   `u(X,Y) = Y | 0 < X` gives `u(0,Y) = Y`.
   Mode 1 selects all eligible literals, mode 2 excludes positive
   equations, mode 3 selects only disequations, and mode 4 selects
   literals sharing a variable with those eligible in mode 2. Mode 0
   is the default. The instance is made before anything the clause
   generates, as in Vampire. With `thitd=1` (Vampire's `thitd=on`), a
   clause whose selected literals are true in arithmetic by themselves,
   such as `~(X < Y) | ~(0 < Z) | X*Z < Y*Z | p(X)`, leaves the active set
   when its turn comes and generates nothing. The solver that checks
   AVATAR's models decides this, with the variables read as constants, so
   products of variables count here. Theory axioms and clauses derived
   from them alone stay (`cnf_theory_only`, `src/fol/sat.c`).

   Beside these simplifications, the active ground units that compare or
   equate terms are refuted together by linear arithmetic (Fourier-Motzkin
   with integer tightening, and the products of their equations with the
   monomials of their nonlinear terms), the arithmetic part of Vampire's AVATAR
   modulo theories: the refuted core's negation is an
   `arithmetic_tautology` step that resolves with the units to the empty
   clause ([avatar.md](avatar.md), Arithmetic of ground units). An
   element's value in one arithmetic sort says nothing of its value in
   another in the merged model below, so a literal that would read a term
   in a second sort is left out of the rows.

   For a single ground arithmetic conjecture, the printer can replace
   the original literal with `$true` in the file record. Strict replay
   checks the cited original's role and name, then evaluates that literal
   independently with exact fractions. It accepts equality, disequality
   and the four order comparisons, with optional negation. Terms may
   use `$sum`, `$difference`, `$product` and `$uminus` on integers, rational
   numerals or finite real decimals of a single sort. Mixed sorts,
   exponent notation, more than 64 term nodes, term paths longer than
   12 nodes and arithmetic overflow give `Unknown`.

   This profile requires exactly six records. After the file record,
   `negated_conjecture`, `nnf_transformation`, `skolemisation`,
   `cnf_transformation` and `evaluation` must each cite the preceding
   record and conclude `$false` with the expected role and status. No
   witness or auxiliary premise is allowed. The proof identifies the
   conjecture by its file and name, so a replacement literal that is
   itself true under that name also has a valid fold. See
   `tests/atp/native_tff_early_fold.sh`.

   A four-record certificate can establish one existential equation or
   strict `$less` comparison. The input must bind one or two distinct
   variables of one arithmetic sort, all used. The `theory_normalization`
   record cites the original file and conjecture. It must preserve the
   relation, argument order, binders and expression tree, except that
   one closed side may become a numeral of exactly the same sort and
   value. The `negated_conjecture` record negates that result unchanged.
   The `instantiation` record supplies one numeral per binder in order.
   Each occurrence must have exactly the stated replacement. Only a
   ground instance whose positive literal evaluates to true justifies
   `evaluation` to `$false` from its negation. The same arithmetic and
   size limits apply as for the six-record check.

   The typed source reader recognizes a signed rational numeral with
   a positive denominator in the value position of an instantiation
   binding. This leaves names, citations and untyped annotations
   unchanged. See `tests/atp/native_tff_fold_witness.sh`.

   A universal equation over one arithmetic variable may normalize to
   `$true` when its difference has zero slope and zero constant term.
   The checker requires an explicit `theory_normalization` citation and
   checks the same five subsequent records as for a ground fold. It
   uses exact fractions for both coefficients and refuses products of
   two variable-containing terms.

   For an implication that normalizes to `~ A | A`, the checker verifies
   each original atom independently. A declared unary predicate must
   have two ground applications whose arguments evaluate to the same
   displayed numeral of its domain. For a universally quantified
   implication between equations, each equation must have nonzero
   slope and the displayed numeral must be its exact root. This proves
   both equations equivalent to the printed equality without any
   rounding or division. The negation introduces a single declared
   Skolem constant only in the quantified case. The binding, signed
   conjunction, two separate unit projections and resolution to
   `$false` must match their cited records. See
   `tests/atp/native_tff_scalar.sh`.

   A closed Boolean quantifier prefix can also produce a direct file
   record containing `$true`. For this monomorphic fragment of first-order
   logic with Boolean terms (FOOL), strict replay evaluates the original
   over both values of every `$o` binder. It checks every branch, including
   branches that do not affect the truth value. Boolean variables can
   appear as formulas and nested formulas as operands of Boolean equality
   or disequality. Conjunction, disjunction, negation, implication and
   equivalence are supported. The same six records and direct file
   citation are required as for a ground fold.

   This profile allows up to eight simultaneous variables, 32 levels
   of formulas and 16384 formula visits. It rejects free or shadowed
   variables, other sorts, user symbols and declarations. It does not
   handle polymorphic input. See `tests/atp/native_txf_boolean.sh`.

   A separate ground profile accepts Boolean propositions and unary
   predicates on propositions. For a declared proposition `A` and a
   predicate `P`, the file record must expand `P(A)` into
   `(A & P(tt)) | (~A & P(ff))`. The two fresh constants stand for
   the true and false arguments. They may occur only there and in
   derived literals. The original must have a single conjecture and
   two to eight distinct declarations of type `$o` or `$o > $o`.

   The checker verifies the exact case split, negation, negation
   normal form and unchanged ground Skolemization. A cited conjunct
   or distribution over a disjunction can justify a unit or binary
   clause. Resolution must consume a complementary pair and preserve
   the remaining literal, ending with two complementary units. All
   records must contribute to that contradiction. The limit is 32
   records. See `tests/atp/native_txf_expand.sh`.

   A ground equation between two compositions of unary Boolean
   functions can have an erased first-order certificate. The checker
   traverses both sides from the inner applications outward, starting
   on the left. Each internal application gets its own fresh Boolean
   predicate, defined by the exact case split above. The outermost
   case splits must form the equivalence in the conjecture's file
   record. This reconstructs the whole acyclic set of definitions
   even when the proof prints a predicate before its definition.

   Every definition must appear exactly once. The existing first-order
   checker then verifies the negated conjecture, normal forms, named
   clauses and resolution or AVATAR refutation. This path requires
   one conjecture after 2 to 16 Boolean declarations. It allows up to
   32 named applications and 1024 ground proof records, with a depth
   limit of 64 and 8192 bytes per proof formula. See
   `tests/atp/native_txf_composition.sh`.

   For a predicate with one final Boolean argument the checker can
   also expand each use into its true and false branches. A binary
   conjunction or implication in this position gets a fresh definition
   over exactly the surrounding individual binder, if any. This
   equality-free fragment uses only `$i` and `$o`, at most four source
   formulas and at most one universal individual variable per source.
   The checker verifies the complete signature and every source formula,
   reconstructs the definitions and file leaves, then checks the
   clausification, resolution and AVATAR records. The regression driver
   `tests/atp/native_txf_split.sh` covers both ground and quantified
   definitions, changed types, attribution, branches and citations.

   For a typed proof of a predicate universal over its final Boolean
   argument, a nested input `![X:$o] : (P(a,X) => ~X)` evaluates to
   `~P(a,tt)`. The checker reconstructs both branches of the enclosing
   predicate and the two conjuncts of the goal. The proof uses a
   private sort for the selectors and declares every split symbol.
   The ground clauses and the final conflict go through the ordinary
   AVATAR checks. See `tests/atp/native_txf_puz.sh`.

   A typed clause proof can also use one declared individual sort
   alongside uncited Boolean tautologies. Strict replay checks all
   original declarations, arities, argument and result sorts, and
   variable scopes. Each universally quantified Boolean axiom must
   evaluate to true in the finite Boolean checker. Such axioms and
   axioms with nested quantifiers cannot serve as proof premises.

   For ordinary axioms and a single ground conjecture, the checker
   requires direct file citations, the exact typed formulas up to
   binder renaming and a refutation using the negated conjecture.
   It checks negation normal form, unchanged ground Skolemization,
   clause projection from a conjunction, resolution, unit equality
   superposition into one predicate argument, ground unit demodulation
   and closure by negative reflexivity. Each record must contribute
   to the final empty clause.

   This path supports up to 32 original records and 32 proof records,
   arity three, four simultaneous variables, and three literals per
   clause. An ordinary formula has a 256-node and 24-level budget.
   See `tests/atp/native_txf_sorted.sh`.

   For a ground equation whose left side applies an individual-valued
   function to an equation over Boolean arguments, the checker derives
   both truth cases directly from the original declarations and terms.
   The proof may use the selectors `tt` and `ff` only as arguments of
   the declared `$o > $i` functions. This profile also checks removal
   of one duplicate literal by factoring or one reflexive disequality
   by equality resolution. See `tests/atp/native_txf_eq.sh`.

   Quantified propositional definitions may encode false as
   `![B:$o] : B` or disjunction as
   `![B:$o] : ((C => B) => ((D => B) => B))`. The latter always holds
   at true and reduces to `~C => ~~D` at false. The checker verifies
   the original definitions, their full equivalences and the forward
   implications used for clausification. It checks each guarded clause
   with one variable map, then the negated goal and its fresh ordered
   tuple of one or two individual witnesses. Resolution, demodulation
   and equality resolution reuse the sorted clause checker. The driver
   `tests/atp/native_txf_seu.sh` covers both encodings and malformed
   definitions, witnesses and dependent inferences.

   For an erased proof over a first-order subset of a monomorphic
   problem with Boolean arguments, the checker first type checks
   every original declaration, quantifier and formula. This includes
   Boolean variables, formulas as terms, both branches of a conditional
   and scoped local constants. A local definition is checked outside
   its own scope. Only its body can refer to the new constant.

   Every cited formula must be ordinary first-order syntax. The
   checker computes one conservative sort-tag assignment over all
   ordinary formulas, then authenticates the exact cited projection,
   including the original conjecture. Formulas that require Boolean
   expansion cannot be cited through this route. The existing erased
   checker validates the remaining derivation and the final conflict.

   This path requires complete declarations and plain names. It
   excludes arithmetic, polymorphism, tuple terms and parameterized
   or simultaneous local definitions. The limits are 16384 input
   records, 524288 syntax nodes, 64 active variables, 256 local
   constants and 16 nested local bindings. See
   `tests/atp/native_txf_projection.sh`.

   A ground integer `evaluation` can close a single signed `$less` unit
   with `$false` when both sides reduce to exact integers and the signed
   comparison is false. The record must cite the unit and the arithmetic
   theory.

   For a `theory_normalization` file citation, a ground comparison can
   move terms between sides if its sign and exact polynomial difference
   are unchanged. A positive polynomial equation with zero on the
   right can be normalized in a ground integer axiom or conjecture.
   The checker compares the full signed polynomial on the left using
   the original integer constants as atoms.

   For an integer implication with universal premises, the checker
   can retain those premises when negating the goal. The other
   conjuncts must be ground literals or the negation of one universal
   literal that uses a fresh declared Skolem constant. A subsequent
   `instantiation` without explicit bindings must provide complete
   instances of each premise in order. The checker recovers one list
   of distinct ground integers or integer terms shared across the
   premises, verifies every occurrence and preserves the remaining
   ground conjuncts exactly. This covers up to four unary universal
   premises, eight clauses per premise, 16 values and 64 resulting
   conjuncts. See `tests/atp/native_tff_integer_groups.sh`.

   Strict replay also recognizes an equality and its
   reversed complement as a ground arithmetic tautology. An ordinary
   superposition can rewrite one site of a ground positive equality
   using either orientation of a unit equation. The checker matches
   every variable in the rewriting side and preserves the surrounding
   term. See `tests/atp/native_tff_bound_replay.sh`.

   For [inequality splitting](vampire_trace.md), the typed printer declares
   a fresh predicate `P: $int > $o` and emits its definition
   `![X:$int] : (P(X) <=> X != t)`. The checker requires a closed integer
   term `t`. Before the definition, only an independently checked ground
   predicate congruence lemma can use the declaration. A declaration left
   without a definition invalidates the proof.

   The step `inequality_splitting` derives `P(s)` from the cited ground
   unit `s != t` (in either orientation) and that definition.
   The step `inequality_splitting_name_introduction` must derive
   `~P(t)` from that same definition. Run `tests/atp/atp_inproc_tff_ins.sh`
   for the reduction, with the in-process solver, FindProof and SWW662_2.p
   as arguments to include the full problem.

   For a ground integer `arithmetic_tautology` made of signed `$less`
   literals, strict replay negates each literal and normalizes it to
   a difference bound. A negative cycle in the resulting graph proves
   the clause. Both polynomial cancellation and graph vertices use full
   term identity. For example, `f(c)`, `f(d)` and the quoted constant
   `'f(c)'` are distinct unless their terms match structurally. Treating
   applications as independent integer values is sufficient for this
   check. The checker leaves bounds outside the difference fragment
   unverified. See `tests/atp/native_tff_replay.sh`.

   A nonlinear equation can also follow from pairs of integer bounds.
   The checker negates each comparison, reconstructs the exact value
   of every atom from its two bounds and evaluates the polynomial
   difference. Each remaining factor needs a value, even in a product
   with a zero factor. Each cited bound must contribute to the check.
   See `tests/atp/native_tff_fixed.sh` for repeated factors, strict
   bounds, cancellation and overflow.

   Strict typed replay also checks a ground integer `arithmetic_tautology`
   with one positive equation and one or more disequalities. It treats the
   disequalities as negated premises and requires their equations to sum
   exactly to the conclusion. Each term must have a linear polynomial,
   with distinct uninterpreted applications kept separate. The isolated
   integer fixture in `tests/atp/native_tff_equality.sh` exercises this
   implication from SWW602_2 independently of sort erasure.

   A one-parent `resolution` record can reorder a nonempty ground clause.
   Strict replay matches every signed literal to a distinct occurrence in
   the cited clause. Removing duplicates requires a separate factoring step.
   When two ground disjunctions resolve and the solver stores only the
   first occurrence of each surviving literal, the typed proof writer
   reconstructs the full resolvent in parent order. It emits that record
   followed by `factoring` under the original conclusion name only if
   removing repeated signed literals reproduces the stored clause.
   A missing distinct literal or a changed sign prevents reconstruction.
   Run `bin/test_atp_tff --proof-lift` for the focused output checks.

   The strict typed checker also verifies `introduced(tautology, [arithmetic_lemma])`
   for the ground integer square rule `~ $less($product(t,t), 0)`. It
   checks that the two factors are the same well-typed term. Other such
   annotations require their own checked rule.

   For an explicit integer certificate, the native checker reconstructs
   the complements of the clause literals by position. It checks each
   `cut`, `product` and `rounding` in order and requires the final `sum` to equal
   the stated constant and contradict the resulting relation. Only
   equations can take negative multipliers. A cut needs a strict
   combination and exact division. Rounding permits a remainder only
   on the constant and takes the floor, including for negative values.
   The product of two nonnegative rows is strict only when both inputs
   are strict. An equation can also be multiplied by a `$fot` term
   naming an integer constant already checked in the lemma. Each
   product must cite existing rows, have degree at most eight, and
   contribute to the final result. See `tests/atp/native_tff_product.sh`.
   The checker accepts at most 64 items including the final sum.
   An integer `trichotomy` must contain the same endpoints in both
   strict comparisons and the equality. A ground negated conjecture
   literal can pass through `skolemize` unchanged with `status(thm)`.
   See `tests/atp/native_tff_cut.sh` for the live proof and controls.

   A separate real witness check handles a single existential conjecture
   with up to 16 real variables. The four records must normalize the
   original, negate it, instantiate every binder with a decimal, and
   derive false by evaluation. The checker converts `$lesseq(a,b)` to
   `~ $less(b,a)` and matches the conjunction under binder renaming,
   then verifies the printed instance with the cited substitution.
   The supported terms use real decimals, sums and products. For
   `$is_int` the reduced denominator must be one. Comparisons use
   exact integer cross products and return Unknown on overflow.
   Run `tests/atp/native_tff_real_witness.sh` for ARI733_1.

   After an explicit ground `instantiation`, `theory_normalization`
   can normalize the arguments of uninterpreted functions and shift
   both sides of a comparison by the same polynomial. The checker
   compares exact integer polynomials and keeps function identities,
   argument order, literal order and polarity. The two branches in
   `tests/atp/native_tff_cut_branch.sh` use opposite signs on the
   equation multipliers in their cut certificates.

   A ground instance can also lose a disequality if its sides are
   identical integer polynomials. In `tests/atp/atp_inproc_normalized_pivot.sh`
   the witness `f(c) - 1` makes `f(c) != X + 1` false. The remaining
   comparison becomes `f(c) < 1`. When clausification reverses an
   equality in the resulting disjunction, the checker matches both
   operands exactly and preserves each sign and literal position.

   For `introduced(theory_axiom, [])` the checker accepts a positive integer
   equation over numerals, universally bound variables, sums, differences,
   negations and products. Both sides must have identical monomials and
   exact coefficients within the polynomial limits. A copied universal
   identity must match its cited formula up to typed binder renaming.

   For quantified `demodulation`, a cited positive unit equality rewrites
   an equation or disequation under the same ordered integer guards. The
   checker matches the rule variables to terms in the target scope at
   each changed occurrence. All replacements must use the same direction.
   Surrounding terms and guard literals must agree after binder renaming.
   The result may reverse a unit equation or disequation. A copy or
   reversal alone does not count as a rewrite.

   For integer `superposition`, the first cited equality rewrites exactly
   one occurrence from left to right in the second premise. A unit rule
   can rewrite a ground disequation. When both equations have a negative
   integer guard, the result must retain the first guard under the same
   substitution as the rewrite, followed by the unchanged second guard.

   A ground integer equation can also specialize a two-predicate
   clause with one universal integer variable. The unchanged predicate
   fixes the ground witness. The checker substitutes that witness in
   both literals and checks a single left-to-right rewrite in the other
   predicate, preserving both signs. See `tests/atp/atp_inproc_offset.sh`
   for strict replay with and without polynomial sorting and controls
   that change the witness, original input or cited inference.

   For a recursive binary integer function, the unchanged application
   determines the target binder renaming. Either cited equation can
   supply a rewrite for one factor or both identical factors in a
   product, optionally inside a sum with an unchanged second operand.
   The checker uses one substitution for the replacement and all
   its guards, up to the clause literal limit. It requires the signed
   guards of both parents and permits contraction of exact duplicates.
   When polynomial evaluation reverses this equation, its function
   arguments determine the binder mapping for the value and every
   ordered guard.

   Ground unit `equality_resolution` closes a cited disequation
   with structurally identical sides. The check requires a single
   parent and an empty conclusion. See `tests/atp/native_tff_swc434.sh`
   for the eighth-power proof and controls.

   Partial `theory_instantiation` replaces the first universal integer
   with one numeral. The single positive equation can appear anywhere in
   the premise. The checker matches both sides in either orientation with
   one substitution and keeps the remaining binders in order.
   Every omitted comparison literal must evaluate to false after substitution.
   Run `tests/atp/native_tff_partial_order.sh` for the witness and guard controls.

   Quantified `polynomial_evaluation` compares integer polynomials under
   typed binder renaming. Uninterpreted applications share an atom only
   when their symbols and all argument polynomials agree. Numeric
   `evaluation` can fold closed subterms. It can also close a ground unit
   disequality if the two sides have identical integer polynomials.
   Both rules require the cited parent and `theory(arithmetic)`.
   In a ground clause, `evaluation` can also delete false signed
   integer comparisons while retaining a nonempty clause. Replay
   evaluates each removed comparison exactly and matches the remaining
   literals in order with their original signs. The same check applies
   to `theory_normalization` after a checked instantiation. See
   `tests/atp/atp_inproc_false_less.sh` for both paths and their controls.
   The full SWC478_1 certificate and its controls run with
   `tests/atp/native_tff_swc.sh`.

   For an axiom citing a single file record through `theory_normalization`,
   strict replay normally keeps the left side of the equation fixed and compares
   the two right sides as exact integer polynomials over the same binders.
   Opaque integer applications share an atom only if their full terms
   coincide under that renaming. With one universal binder, a numeric
   offset in `A = B - k` may also move to the left as `A + k = B`.
   A direct file citation permits printing a difference as a sum with
   a negated second argument, including a negated integer constant.
   For a ground constant definition, it can also print the exact
   integer value of a closed right side, keeping the left side fixed.

   The retained SWC448_1 certificate exercises two guarded recursive
   calls inside a unary function. Replay checks every comparison under
   the same substitution as the replacement. A rewrite in one guard
   leaves the other guards and equation unchanged. For specialization
   of a universally quantified unit equation, the unchanged side fixes
   the target substitution. Exactly one child on the other side must
   match the cited equation. Evaluation may remove a trailing zero
   addend. To close the final ground clause, every comparison must
   evaluate to false and the disequality must compare identical integer
   polynomials. Run `tests/atp/native_tff_swc448.sh` for the proof,
   altered inputs and standalone checks of the last inference.

   The strict checker binds guarded file records to their cited originals
   after typed alpha-renaming and a limited normalization. It checks
   implication as an ordered disjunction. Both `$lesseq(x,y)` and
   `$greatereq(y,x)` become `~ $less(y,x)`. Quantifiers must name distinct
   integer variables within their active scope. An existential is the
   negation of a universal with a negated body. This lets the checker
   compare the normalized formulas at `nnf_transformation`, verify the
   fresh constant and every substitution at `skolemisation`, and check
   the selected clause at `cnf_transformation`.

   An explicit lane with `norm_ineq=1` uses Vampire's integer inequality
   normalization in simple evaluation. It replaces `L < R` by
   `0 < R + (-L)` and `~(L < R)` by `0 < (L + 1) + (-R)`. The second
   equivalence uses the discreteness of the integers. The proof records
   the replacement as `inequality_normalization` with its parent and
   `theory(arithmetic)`. Strict typed replay checks that exact replacement.

   For rationals and reals, both signs use `0 < R + (-L)` with the
   original polarity. Either sign stays unchanged when the left operand
   is already zero. The same opt-in gate applies. The erased checker
   replays these steps for pure real inputs, including the zero, sum
   and negation introduced by the rule. Rational and mixed real proofs
   remain outside this check. See `tests/atp/native_tff_real_norm.sh`.

   The opt-in mode `norm_ineq=2` also evaluates the terms of each
   newly normalized input comparison before splitting, queueing or
   activating the clause. For example, the bounds `X < 0` and
   `~(X < 3)` become `0 < -X` and `0 < (X + 1) + (-3)`.
   The proof keeps the normalized parent and records `evaluation`
   only when a term changes. Side literals retain their order.
   The new clause inherits the input age, goal status and background
   selection policy. This pass performs no Gaussian elimination.

   `pum=1` (Vampire's `push_unary_minus=on`) rewrites `-(s + t)` to
   `-s + -t` and `-(-t)` to `t` before evaluation, in every clause but
   the theory axioms. It acts in lanes that follow Vampire's clause
   order (`vorder=2`), and the proof records it as `evaluation`.

   In a following evaluation step, strict replay can remove an integer
   zero on either side of a sum under the same binder and fold a closed
   negation. To close a disjunction of ground integer comparisons by
   evaluation, each comparison must be false with its recorded sign.
   `tests/atp/atp_inproc_norm_eval.sh` checks both folds and refuses a
   proof whose last comparison is true at the upper endpoint.

   Normalization can leave every comparison positive. The pure-predicate
   pass before definition unfolding ignores interpreted predicates when
   counting polarities. It can still remove a clause through another
   literal whose predicate is uninterpreted and occurs with only one
   sign. The regression `tests/atp/atp_inproc_norm_ineq.sh` checks all
   three normalized premises with unfolding enabled.

   For an erased proof the same rule takes a clause from clausification
   or equality resolution with deletion. The checker compares both
   operands of every replacement, keeps positive comparisons already
   based at zero, and matches all other literals in order. It uses one
   variable renaming for the entire clause, since numbering can change
   when the first two operands switch places.

   In SWW617_2, rewriting the normalized guard of the empty sum axiom
   with the cardinality equation yields `sum(X,n,n) = 0` under an
   AVATAR assumption. The proof uses nine normalization steps and
   four arithmetic conflicts. The final Boolean contradiction cites
   15 clauses over 12 names. See `tests/atp/atp_inproc_sww617.sh`.

   Premise selection before type erasure can remove the only formula
   that requires a particular sort tag. Strict replay type-checks every
   original formula and declaration, including unused axioms. It first
   compares the proof leaves with the full erasure. If the tagged
   erasure differs, it can recompute tags for the set of cited inputs,
   retaining all declarations and reserved names. Every leaf must match
   the same erasure, including its source name and role.

   For a single uninterpreted sort, the checker can also project
   a one-condition Horn encoding back to its predicate clauses.
   It verifies the fresh conditional and truth symbols and the helper
   `ifeq(A,A,B,C) = B`. The conditional rule must match its source
   clause under one variable renaming. Hyperresolution cites that
   rule, a ground fact and the helper. The resulting predicate must
   rewrite the target from the same Skolem tuple to `true != true`
   before the final contradiction. See `tests/atp/native_tff_release.sh`
   for both input canonicalization settings.

   When a lane uses both `int_bijection=1` and `tfa_fsine=1/2/0/0`,
   the checker can reconstruct that selection from the typed input.
   The subset must include both inverse laws and every cited formula.
   In SWW635_2, ten cited originals alone omit the integer-side inverse.
   The full set of 76 formulas needs extra tags. The 34 selected
   formulas support the bijection and keep the tag on the map sort.

   The conjecture introduces 21 Skolem symbols. An authenticated
   equation `t = m + 1` identifies both fresh constants as integers.
   Thus `m <= i < m + 1` forces `i = m` when `i` is also an integer.
   The proof removes duplicate literals after equality resolution.
   Replay contracts only identical signed literals before checking
   the remaining clause under a single variable renaming. A fold
   can start from an equality resolution result and must apply every
   cited equality and ground definition. The 246-record proof and
   negative controls run with `tests/atp/native_tff_sww635.sh`.

   SWW664_2 uses `tfa_simple=1,int_bijection=2,ev_keep=1`. The
   checker reconstructs simple evaluation and the inverse laws together
   on all 76 original formulas. It requires the same sort assignment
   for every cited leaf. With an untagged integer domain, an erased
   `introduced(theory_axiom, [])` record may supply eight closed laws.
   The checker recognizes commutativity and associativity of addition,
   the additive inverse law, the right identity `X + 0 = X`, trichotomy
   in the form `X < Y | Y < X | X = Y`, asymmetry of strict order,
   double negation and distribution of negation over addition. Each
   formula must match its schema up to bound variable renaming.
   See `tests/atp/native_tff_integer_laws.sh`. Ground AVATAR components
   match as multisets with signs and multiplicity preserved. Each ground
   equality may reverse independently. Superposition of double negation
   and distribution derives a rewrite
   of a negated difference used in the proof. Two branch conflicts
   close the refutation over six Boolean names. See
   `tests/atp/atp_inproc_sww664.sh` for the live search and
   `tests/atp/native_tff_sww664.sh` for the saved certificate and
   altered input checks.

   SWW641_2 uses `ev=3,sel_untag=1` with `tfa_simple=1,int_bijection=2`.
   On monomorphic arithmetic input, `sel_untag=1` tells selector 1010
   (`select=14`) to discount the generated unary tag around a variable
   on either side of a positive equality. A negative binary predicate
   can then win the size tie against the tagged equation in the
   extensionality axiom. The lane keeps the tags in every clause and
   proof step. Passive weights and term order stay unchanged.

   Both string recurrences use the original successor rewrite. Replay
   expands one application of a flat, nonrecursive function definition
   with distinct variable arguments, checking the whole clause under
   one variable renaming. A positive `int_less(t,t)` can be removed
   when both operands are the same ground term of known integer sort.
   The remaining branch assumptions must match exactly. Four cited
   clauses close the three Boolean components in the 212-record proof.

   With `ev=2` the same selector produces a 216-record proof that
   commutes integer offsets under predicates. Replay follows the only
   changed argument to a sum whose two operands change places. The
   offset must be an integer numeral and the other operand must be
   a known integer constant or a variable used directly in an unchanged
   integer comparison. The predicate, polarity, surrounding terms and
   other literals must match. See `tests/atp/atp_inproc_sww641.sh` for the live proof and
   `tests/atp/native_tff_sww641.sh` for altered certificates and input.

   In an isolated monomorphic arithmetic lane, `tfa_iff=1` prints a
   universally closed axiom equivalence as two implications. Sort
   analysis still sees the entire axiom. Printing each copy with its own
   polarity keeps witness guards on the negative copy of a universal
   quantifier. In the other direction the empty-set axiom can now yield
   `~member(X,empty_set)` directly. Nested equivalences and conjectures
   retain their connectives.

   With `tfa_iff=2` the printer also counts predicate polarities in the
   selected problem with the conjecture negated. It recognizes a unique
   definition `P(X) <=> B(X)` whose head lists all bound variables in
   order, treating every definition body as mixed. Positive uses need
   only `P => B`, negative uses only `B => P`. Restoring the definition
   can only enlarge P in the first case or shrink it in the second, so
   the remaining formulas stay true. Recursion, duplicate definitions
   and mixed uses retain both directions. The default `tfa_iff=0` keeps
   the original translation.

   SEV424_1 and SEV425_1 use `tfa_iff=2,tfa_simple=1,tfa_fsine=1/2/0/0`.
   Replay reconstructs the implications from the typed input under one
   common selection and policy for every file leaf, then checks the
   clausification, arithmetic and cited Boolean conflicts. See
   `tests/atp/atp_inproc_sev425.sh` and `tests/atp/native_tff_sev425.sh`.

   SWW604_2 uses `tfa_fsine=1/3/0/0` with ordinary tags. At depth
   two the selection omits the array projection axiom `elts_def1`.
   At depth three it retains 33 of 107 formulas, including the
   projection and all 17 cited originals. The checker reconstructs
   these tags before checking the proof leaves. When a duplicate
   removal step cites ground definitions, replay first folds each
   definition into the source clause in citation order. Every fold
   must change the clause, and there must be a repeated signed
   literal to remove. See `tests/atp/native_tff_sww604.sh`.

   In SWW586_2 the clausifier names five existential alternatives
   before Skolemization. Each new predicate is defined by a closed
   equivalence. Its arguments must be the distinct universal binders
   in order. The body can use only symbols already in the signature.
   The checker verifies the implication taken from each equivalence
   and computes extended negation normal form from the original axiom.
   It then expands the five cited definitions in the folded formula,
   renaming bound variables to avoid capture. The result must match
   that normal form up to bound variable names. Only these checked
   transformations can support the subsequent witness tuples.
   The 295-record proof in `tests/atp/native_tff_sww586.sh` ends with
   a Boolean contradiction over 16 AVATAR names.

   The live SWW638_2 regression in `tests/atp/atp_inproc_sww638.sh`
   selects negative membership with `select=28` and resolves it with
   a ground fact. Its 208-record proof checks the five predicate
   definitions in the fold of the membership inversion axiom. Removing
   a definition, a demodulator, a branch assumption or a final conflict
   premise leaves the proof unverified.

   SWW648_2 ends with equality resolution on a reflexive disequality.
   Its lifted proof has nine typed witness declarations and 65 formulas.
   The strict checker in `tools/atp_cli/pc_tff_lift_replay.c` checks the
   original signature and all proof terms before projecting the formulas
   to first-order clauses. This path accepts one ordered block of fresh
   constants of declared user sorts. Each existential in the cited
   normal form must match the next declaration, sort, `bind` annotation
   and Skolem name. The checker then reconstructs the simultaneous
   substitution and verifies all file citations under one sort erasure.
   Universal axioms can have more quantifiers within conjuncts.

   Projection preserves the operands of integer sums and comparisons
   so the two `evaluation` steps must justify the arithmetic changes.
   The closing rule requires a single cited disequality with identical
   sides and a false conclusion. `tests/atp/native_tff_sww648.sh` exercises
   the typed proof, a variable renaming and malformed witnesses, premises
   and arithmetic steps.

   A lifted proof can also close by resolving complementary units or by
   an AVATAR conflict. A direct Skolem step from the negation of a
   universal goal checks the ordered binders of its single universal
   prefix. The matrix must be quantifier-free. Replay computes negation
   normal form and the witness substitution from the cited premise.
   A ground goal may need only Boolean guard declarations. With no
   witness the Skolem step must introduce no symbol.

   Each fresh nullary Boolean declaration must have one matching AVATAR
   definition. The checker validates the component bodies, signed split
   clauses and the final conflict on exactly the cited clauses. Removing
   a sort tag can leave a true component. A superposition into this
   component must retain the equality clause and add the negation of
   that component's own guard. See `tests/atp/atp_inproc_sine_tags.sh`
   for strict replay of both input age settings, a ground goal, an
   unsplit unit conflict and altered certificates.

   In the sorted TF0 path, a projected tag identity permits one
   substitution in the other superposition premise. Its binders must
   retain the sorts of the variables in the substituted term. A ground
   demodulator may carry negative AVATAR guards. It must leave the
   target variables untouched and preserve every guard. If removing
   a ground tag projects the demodulator to true, a rewrite may only
   reproduce the entire original ground clause. Equality
   resolution with deletion requires a variable side. The mutation
   controls in `tests/atp/native_tf0_lifted.sh` distinguish these
   simplifications from superposition on PUZ135_1.

   In SWW603_2 two AVATAR definitions use a generated predicate
   before its introducing clause appears. The checker reads the exact
   `new_symbols(definition, [def0])` annotation from that clause. It
   checks that the name is fresh in the typed input and has a single
   owner. Every clause in conjunctive normal form (CNF) introducing or
   using this predicate through `cnf_transformation` must cite the same
   Skolemized matrix. All five clauses must match one reconstruction of
   definitional CNF with a consistent name, up to literal order and
   variable renaming within each clause. Only then can AVATAR use the
   predicate with its checked arity. The checker still verifies the
   Skolem witnesses, file records, branch premises and final conflict.
   This path supports a single fresh numbered predicate per declaration.
   See `tests/atp/native_tff_sww603.sh`.

   In SWW597_2 the full problem requires `tag_map_int_color`. The six
   cited inputs require only `tag_uni` and `tag_color`. After matching
   these inputs the checker verifies the nested reads, the integer
   successor conflict and the final 11 Boolean clauses. See
   `tests/atp/atp_inproc_sww597.sh`.

   Strict typed replay checks `gaussian_variable_elimination` on a
   clause with one integer binder. It reads a ground witness from the
   surviving literals, substitutes it for the binder, and verifies that the
   cited disequality becomes false using exact integer polynomial equality.
   All other literals must match the instance. The step must cite the
   checked parent clause and `theory(arithmetic)`.

   The term ordering puts the registered symbols lowest in the precedence,
   numerals below operations, and a numeral the search creates joins them
   (`fol_arith_order`, as Vampire ranks interpreted symbols below the
   rest); the superposition literal ordering puts an arithmetic comparison
   (`int_less`, `$is_int`, `$is_rat`) below an equation, which is below
   every other predicate. Under LPO a recursive definition such as
   `~int_less(int_0,N) | u(N,Y) = f(u(int_sum(N,int_m1),Y))` then keeps
   its equation maximal, and its ground instances unfold `u(int_2,c)`
   toward arithmetic while evaluation decides the guards.

   An input clause that arithmetic makes true stays: the numeral facts of
   item 5 (`int_sum(int_m1,int_1) = int_0`) are the rewrite rules that bind
   a variable under an operation (`int_sum(X,int_1)`).
   Each step holds in the standard models, and in the model of the erased
   problem the argument below builds: the domains, all countably infinite,
   merge by identifying them, so every element is an integer, a rational
   and a real at once and each operation applies to all of them, as the
   theory axioms already assume. Which integer a real numeral is stays
   unknown there: evaluation takes a numeral operand only from the
   operation's own sort (`fol_ar_num_in`), and leaves an equation between
   numerals of two sorts open. A proof cites the step's parent and
   `theory(arithmetic)`, and the proof checker abstains on such a step
   rather than refute it in a pure first-order countermodel.

Proofs cite the axioms and facts as `introduced(theory_axiom, [])`, named
`int_less_transitive`, `rat_value_3`, and so on; a normalized record as
`inference(theory_normalization, [status(thm)], [file(...)])`.

#### Arithmetic as Vampire reads it: `vorder=2`

A lane that follows Vampire's search ([vampire_trace.md](vampire_trace.md))
needs its clauses too, so under `vorder=2` items 1 to 6 change:

- Formulas stay as written. Only `$difference`, `$lesseq`, `$greater` and
  `$greatereq` go, and no formula is evaluated or normalized before
  clausification (`g_ta_as_written`, `tools/atp_cli/tff_erase.c`).
- The theory axioms are the clauses of `Shell/TheoryAxioms.cpp`, at the
  front of the units and in Vampire's order (`k_ta_vampire_axioms`,
  `tools/atp_cli/tff_arith.c`). `tha=2` keeps the cheap ones, `tha=1` none.
  Each is put before the last one made, so their literals are numbered from
  the last axiom of the list to the first (`fof_lane_choose`).
- Clauses are evaluated as Vampire does it (`fol_arith_evaluate`): when one
  enters the unprocessed queue, before subsumption. All inputs are evaluated
  before the first one leaves that queue (`cnf_vg_evaluate_inputs`). A theory
  axiom is not evaluated, but the component it is split into is
  (`cnf_vg_axiom_part`): commutativity is a tautology to `ev=1`, and kept it
  would rewrite sums against the order that evaluation writes them in
  (`tests/atp/atp_inproc_axiom_component.sh`). `ev=4` turns evaluation off.
- Forced evaluation (`ev=1`) writes the arguments of a literal in normal form
  and then decides the literal where Vampire does (`fol_arith_decide`): two
  equal sides, or a comparison of two numerals. The other lanes decide more,
  such as X < X + 2.
  It takes the conclusions of an activation last first, as they enter the
  queue (`cnf_vg_evaluate`), so the last one gives its new terms the lower
  ages.
- Cautious evaluation (`ev=2`, `ev=3`) waits until the clause is selected
  (`cnf_ev_cautious`), so ~ 3 < 5 can be an active clause. A sum whose order
  alone would change stays as it is. The evaluated clause keeps the age of the
  selected one, as after the cancellation and variable elimination that wait
  with it (`cnf_inference_age`).
  A selected clause that a cautious rule shows true, or whose simpler form
  is smaller, generates nothing more, whatever becomes of that form
  (`cnf_cautious_retire`). Only a theory axiom itself is exempt: a clause
  that one rewrote is an ordinary clause.
- `sos=4` is Vampire's `sos=theory`: the theory axioms start active and are
  not combined with one another. Unlike `sos=2`, which does the same to all
  axioms, it restricts nothing else, so two clauses of the problem need no
  goal among them. `sos=5` also selects every literal of a theory axiom
  (`sosts=on`).
- `sstl=N` is `sos=theory` with a `sos_theory_limit`. The theory axioms wait
  in passive like any clause, and a clause that they alone gave is dropped
  when more than N inferences lie behind it (`cnf_consider_ready`). A lane
  under either option claims no saturation. See
  `tests/atp/atp_inproc_theory_support.sh`.
- Ground literals that arithmetic refutes together are left to `smt=2`
  ([avatar.md](avatar.md#equality-and-arithmetic-together-smt2)). Vampire
  does not find such a refutation without Z3 either.
- Symbols are numbered at their declarations, numerals and operations where
  the parser first builds them. In the precedence integers come before
  rationals and reals, a numeral is ranked by denominator, absolute value
  and then sign, and unary minus is above every other symbol
  (`fol_arith_order`).

A decided conjecture's proof is the decision's own refutation
(`tools/atp_cli/tff_cert.c`), in the problem's words:

- the conjecture, its negation, and that in negation normal form with its
  existential variables as Skolem constants and its defined predicates
  unfolded (`skolemize`, with `new_symbols(skolem, [...])` and `bind(X, sk)`
  for each constant);
- each axiom an instance comes from, its clause (`clausify`), the instance
  (`instantiation`, with `bind(X, t)` for each variable), and the instance
  normalized, its false literals dropped and its defined predicates unfolded
  (`theory_normalization`);
- each clause the decision learned, negating literals that arithmetic
  refutes together, as `introduced(tautology, [arithmetic_lemma, ...])`
  with a certificate (below);
- binary resolutions down to `$false`, with a resolvent that repeats a
  literal factored in a step of its own. The SAT solver solves the clauses
  again with its learned clauses logged, and each learned clause, then the
  empty clause, follows from the clauses before it by unit propagation, a
  chain of resolutions. Only the steps the empty clause needs are written.

The arithmetic certificate writer identifies a source axiom by its
input occurrence. An included file can reuse a label from another file,
even for a different formula. The writer emits the selected formula,
including its own normalization annotation, and keeps separate records
for distinct definitions with the same label. The regression driver
`tests/atp/atp_tff_duplicate_sources.sh` exercises both include files of
DAT033_1. The `--arithmetic-sources` test of `bin/test_atp_tff` runs a
monomorphic input, a polymorphic copy and another monomorphic input
in the same process, checking source identity after each reset.

The strict checker can replay a bounded decision certificate over
user sorts and integers. It checks every input and selects a unique
source by label, role and complete formula. Different includes may
reuse a label. A moved integer offset must match under the same binder
map. For each instantiated clause, a cited universal equivalence can
replace one signed predicate while preserving the other literal.
The ground proof uses integer trichotomy, a checked cut and sum,
factoring and resolution. A witness is available only after the
complete Skolem substitution checks. The regression driver
`tests/atp/native_tff_instances.sh` rejects the earlier misattributed
proof and each mismatched file leaf independently.

The proof refutes each learned clause's literals again with the steps of
the refutation recorded (`tv_certify`): through Fourier-Motzkin
elimination each row keeps the combination of the case's items it is, and
a rounding or a cut of a combination becomes an item of its own. Each case
of that refutation (a sign of each disequation and unsigned atom it splits
on) becomes a lemma of its own, whose clause adds the negations of the
case's split literals, and each split literal's three signs are a clause
`introduced(tautology, [trichotomy])`; the resolution chain puts the cases
back together. A lemma's certificate names its hypotheses `h1`, `h2`, ...,
the negations of its clause's literals by position, each a polynomial
compared with 0: `$less(a, b)` is `b - a > 0`, `~ $less(a, b)` is
`a - b >= 0`, and `a = b` is `a - b = 0`. It lists the items it derives,
in order, then how they refute the case:

| Step | Item |
| --- | --- |
| `cut(c, [x:m, ...], d)` | the combination over `d` (`d` divides every coefficient, the constant too) is `> 0` over integers, so `c`, it minus 1, is `>= 0` |
| `product(p, x, y)` | `x` times `y`, `>= 0` (`> 0` when both are) |
| `product(q, x, $fot(t))` | the equation `x` times the term `t`, `= 0` |
| `square(s, $fot(t))` | `t` times `t`, `>= 0` (`t` an atom, or the sum or difference of two) |
| `rounding(r, [x:m, ...], d)` | the combination, `>= 0` with `d` dividing every coefficient but the constant, divided by `d` with the constant rounded down |
| `antisymmetry(a, x, y)` | `x` is `p >= 0` and `y` is `-p >= 0`, so `a` is `p = 0` |
| `equation(e, [x:m, ...], d, $fot(l), $fot(r))` | the combination, of equations, is `d` times `l - r`, so `e` is the equation `l = r`, printed so; over a sort other than `$int`, `$rat` and `$real`, one equation with multiplier 1 or -1 and `d` 1, its sides kept or swapped |
| `congruence(g, h, x)` | `h` is an equation; `g` is the literal `x` with every occurrence of `h`'s left side, as printed, replaced by its right side at once |
| `sum([x:m, ...], k)` | the combination is the constant `k`, which violates its relation |

A combination is `= 0` when all its items are equations, `> 0` when a
strict item has a positive multiplier, else `>= 0`; its multipliers are
integers, positive except on equations. The generator and checker
divide accumulated coefficients at their full arithmetic width, even
when the multipliers fit in 64 bits. A literal's polynomial, and an
atom compared with another, has the arguments of its atoms normalized too,
so `mod($sum(0, 0), x)` and `mod(0, x)` are one atom. A case that is false
without arithmetic has `identity(h)` (`h` is `a != b` with `a - b` normal
0) or `complementary(h, h')` instead, after the steps it needs; `h` and
`h'` may name equation and congruence steps.

When the decision's own refutation needs equations substituted (the
equations integer bounds imply, `c <= x <= c`, and the wide pass's
eliminations, `tv_elim`), the certificate derives them: `x = c` by
antisymmetry from the two bounds, each its literal cut when strict and
rounded by `x`'s coefficient; each equation the elimination solves for an
atom `a` (unit coefficient over `$int`), printed `a = v` with `a` gone from
`v` (`equation`, unless the literal is printed so already); and each
literal the substitution changes, rewritten with it (`congruence`). An
arithmetic equation printed so that the rewrite would miss an occurrence
its normal form has is first printed in normal form (`equation`). A
disequation the leaf splits on that the case reads otherwise than the
lemma prints it (rewritten, or normalized) gets a third case clause for its
zero sign, the lemma's literals and `l = r`, refuted as `complementary` to
the rewritten disequation, so that its trichotomy resolves.

When no equation of a case has a unit coefficient left, the wide pass
also solves an integer equation `a x + b y + c = 0` of two atoms over a
parameter (`tv_param`): with `g = gcd(a, b)` dividing `c`, its integer
solutions are `x = x0 + (b/g) t` and `y = y0 - (a/g) t` for a fresh
integer constant `t`, and the other literals are rewritten with both. So
`5a + 11b = 1` with `-36 < ab < -2` becomes a polynomial in `t` alone,
which the integer root bound refutes (ARI664_1, ARI667_1, ARI668_1). A
case refuted that way keeps no certificate: the parameter is no
consequence of the literals.

Before a certificate is written it is redone over the polynomials of its
literals (`tc_check`), apart from the rows the decision computed with:
each step's polynomial and relation, the multipliers' signs, the
divisions, the rewrites, and the final constant. A learned clause whose
certificate fails that keeps no certificate.

Past the replay's caps (64 clauses a formula, 100000 conflicts) the proof
cites the decided conjecture as `inference(arithmetic_decision,
[status(thm)], [...])` with the conjecture and the axioms the decision read
as parents. The dependency list keeps each distinct input occurrence
once, in first-use order, including its own normalization. The erased
first-order writer binds these annotations by label and emitted record
ordinal, skipping dropped true axioms. Fresh generated symbols keep
their name-based introductions. A fallback citation can still print
the same file and label twice after include expansion. Without a full
refutation the checker leaves `arithmetic_decision` unverified.

**Soundness.** Every axiom and fact holds in the standard model of its sort
(the integers, the rationals, the reals), and evaluation only replaces a
term by its value there (a `$real` numeral is a rational, and so is every
value computed from numerals). Normalization replaces a literal by one
equivalent in every ordered commutative ring, or for `$int` in the
integers. The decision reaches its contradiction by weakenings (a dropped
universal or literal), instances of axioms and steps that hold in the
standard models: a product of nonnegative quantities is nonnegative, a
square is nonnegative, a nonnegative combination of inequalities holds, a
bound on an integer quantity rounds to an integer, and a sign split
covers every sign. Each clause the SAT solver learns negates literals that
cannot hold together (a refuted core, or a disjunct the asserted bounds rule
out), so it holds, and a skeleton with no model left means no assignment of
the atoms satisfies the instances. The wider pass changes only which instances are tried (an
instance of a universal clause holds whatever terms of the right sorts its
variables are bound to, and an `$int` variable is only bound to an `$int`
term), its Skolemization of an axiom keeps the axioms satisfiable (a model
extends to the fresh symbols, the witnesses, which occur nowhere else), and
its substitutions and dropped disjuncts follow from the literals of the
case. A refutation of the translation therefore refutes the problem
in every model that reads the arithmetic symbols in the standard way. The
axioms of the first row make every theory sort infinite
(in `X < Y | Y < X + 1` with `Y = X`, irreflexivity leaves `X < X + 1`, so
`X`, `X + 1`, `X + 1 + 1`, ... are all distinct), so it is monotonic and
needs no tag: by the downward Lowenheim-Skolem theorem a model of the
tagged problem has a countable one, in which the finite monotonic sorts
grow to countably infinite too, and the merge of the domains in the
argument above goes through.

**Incompleteness and exact pure-arithmetic models.** The axioms do not
determine the integers or the reals: no first-order axiom set does for the
integers, and this one also omits induction and the facts about numerals beyond
those listed. A model of the erased translation is therefore no evidence for a
model of the problem, so the one-element-model claim of the FOF front end and
saturated searches never report Satisfiable or CounterSatisfiable (`g_cli_tfa`).
However, before erasure, `ta_find_countermodel` (`tools/atp_cli/tff_erase.c`)
checks monotyped pure-arithmetic problems whose formulas use only arithmetic
operations, numerals, 0-arity arithmetic constants, and an existential witness
prefix (existential quantifiers in axioms, universal quantifiers in the
conjecture). When an explicit rational assignment evaluates every axiom to true
and the conjecture to false in exact 3-valued Kleene arithmetic (rejecting any
division by zero, rounding tie, or overflow), the witness holds in the standard
model `(Z, Q, R)` and both `FindProof` and Wolfram Language `TFindProof` report
`CounterSatisfiable` (or `Satisfiable` when there is no conjecture).
`ta_prove_existentials` proves an existential conjecture of the same kind
by a witness that makes it true; under `--proof` the proof is the negated
conjecture's instance at the witness (`inference(instantiation, ...)` with
a `bind(X, value)` for each variable) evaluated to `$false`
(`tc_witness_proof`). Both try the variables' values from a pool
(small integers and fractions, the problem's numerals and their neighbors)
on a grid, and for the last variable also the roots of its literals' sides
with the other values fixed, the points between and beyond them, and for
an integer the integers next to each root (`ta_cm_solve_last`): a literal
linear in the variable keeps its truth between two roots, so these values
meet every way of satisfying such literals, as `0.4 X + 5.2 <= Y <= 0.25 +
1.5 X` at `X = 5` gives `Y` between `7.2` and `7.75` (ARI733_1).

## Booleans as terms (TX0)

TPTP's TX0 is TF0 with FOOL (first-order logic with Booleans as terms):
`$o` arguments and variables, formulas in term position, `$ite` and `$let`.
`tools/atp_cli/tff_fool.c` translates it to TF0 before the type check, after
Kotelnikov, Kovacs, Reger and Voronkov, "The Vampire and the FOOL" (CPP
2016) and "A Clausal Normal Form Translation for FOOL" (GCAI 2016), with
Vampire's names for the fresh symbols (`bG`, `iG`, `lG`). The arithmetic and
the sort erasure above then run on the result, so FOOL and arithmetic
combine.

1. **The sort for `$o`.** `$o` as a sort becomes a fresh sort `bool` with
   two constants and the axiom `tt != ff`. A `$o` argument of a declared
   symbol has sort `bool`, and `$true` and `$false` as arguments are `tt`
   and `ff`.
2. **`$o` variables.** A quantifier over `$o` variables is expanded:
   `! [X: $o] : F` becomes `F[$true] & F[$false]`, and `?` a disjunction.
   This is the case split that the CPP paper's FOOL paramodulation makes,
   done once on the input, and it keeps the axiom
   `! [X: bool] : (X = tt | X = ff)` out of the problem: its variable side
   superposes into every term of every sort. The `$o` parameters of a
   `$let` function are expanded the same way. An expansion that would copy
   more than 65536 nodes on one path, or bind more than 8 variables at
   once, keeps its variables, of sort `bool`, with that axiom; such a
   variable in formula position reads `X = tt`.
3. **Formulas as terms.** A formula `F` in term position (a predicate
   application, a connective or a quantifier as an argument) is split out of
   the atom `A[F]` around it: `A[F]` becomes `(F & A[tt]) | (~F & A[ff])`,
   with `F` named by a fresh predicate, `! [xs] : (bG(xs) <=> F)`, `xs` its
   free variables, unless it is a literal, since the split holds it twice.
   So every `$o` symbol stays a predicate, and no term of sort `bool`
   remains but `tt`, `ff`, the kept variables of item 2 and the `bG(xs)`
   below. Here the
   translation departs from the papers, which name every formula in term
   position by a term `bG(xs)` and leave the case split on it to FOOL
   paramodulation, a rule this back end does not have. Each split doubles
   its atom, so an atom splits out at most three formulas; a further one
   becomes `bG(xs)`, defined by
   `! [xs] : ((F => bG(xs) = tt) & (~F => bG(xs) = ff))`.
4. **Equations of `$o` terms.** `s = t` is `s <=> t`; `s = $true` is `s` and
   `s = $false` is `~s`; between two kept variables the equation stays a
   term equation.
5. **`$ite`.** In formula position `$ite(c, F, G)` reads
   `(c => F) & (~c => G)`, with `c` named by a fresh predicate,
   `! [xs] : (bG(xs) <=> c)`, unless it is a literal, since the reading
   holds it twice. In term position `$ite(c, s, t)` becomes `iG(xs)`,
   defined by `! [xs] : ((c => iG(xs) = s) & (~c => iG(xs) = t))`. A
   condition that folds to `$true` or `$false` picks its branch.
6. **`$let`.** `$let(types, definitions, body)`: each binding
   `f(Ys) := s` defines a fresh `lG` over the free variables `xs` of `s`,
   `! [xs, Ys] : lG(xs, Ys) = s` (or `<=> s` for a `$o` binding), and
   `f(us)` in the body reads `lG(xs, us)`. A binding shadows a symbol of the
   same name in the body, and the bindings of a list are simultaneous: each
   definition reads the symbols outside the `$let`, so `[a := b, b := a]`
   swaps `a` and `b`, and `bad := $ite(c, $true, bad)` reads the declared
   `bad`. A tuple binding `[c1, ..., cn] := t` binds each `ci` to component
   `i` of `t`, which distributes through `$ite` and `$let` down to a tuple
   `[t1, ..., tn]`.

Each definition is an axiom record named after its symbol (`iG0_def`), and a
proof cites it as `introduced(definition, [new_symbols(definition,
[iG0])])`; the axioms of `bool` (`bool_distinct`, `bool_exhaustive`) are
cited as `introduced(theory_axiom, [])`. Two variables of one record that
share a name are renamed apart (`Y_1`), since a `$let` body can bring a
definition's variable under a binder of the same name. A symbol without a
declaration has the type of its first use, as in TPTP.

**Soundness, both ways.** The translation and the problem are
equisatisfiable, conjecture negated:

- A model of the problem gives one of the translation: read `bool` as the
  two truth values, `tt` as true and `ff` as false, and each fresh symbol
  by its definition (`bG(xs)` is the value of `F`, as a predicate or as a
  term of sort `bool`, `iG(xs)` the branch the condition picks,
  `lG(xs, ys)` the value of the definition). Every definition and `bool`
  axiom holds, and every record keeps its value: a quantifier over `$o` has
  the value of its two instances, and a split
  `(F & A[tt]) | (~F & A[ff])` the value of `A[F]`, since `F` has one of
  the two.
- A model of the translation gives one of the problem: `tt` and `ff` are
  distinct, and every term of sort `bool` in the translation is a kept
  variable, `tt`, `ff`, or a term `bG(xs)`, which the two cases of its
  definition make `tt` or `ff`. When no variable of sort `bool` is left,
  restricting `bool` to those two elements changes the value of no
  formula; when one is, the axiom `bool_exhaustive` already makes them the
  whole sort. Reading `tt` as true then gives a FOOL model, by induction on
  the records with the definitions: a predicate takes at a truth value
  what it takes at `tt` or `ff`.

A definition fixes its symbol's value at every argument, so the definitions
of symbols that occur in the conjecture add nothing to what follows from the
axioms. With the erasure above sound in both directions, a TX0 theorem is
proved through its translation, and a model of the translation is a model of
the problem: FindProof reports Satisfiable and CounterSatisfiable for TX0
problems without arithmetic, and still never for one that uses an
arithmetic sort.

## Polymorphism (TF1)

TPTP's TF1 is TF0 with rank-1 polymorphism (Blanchette and Paskevich, "TFF1:
The TPTP Typed First-Order Form with Rank-1 Polymorphism", CADE 2013): type
constructors (`list: $tType > $tType`), polymorphic symbols
(`cons: !>[A: $tType]: (A * list(A)) > list(A)`), type variables bound in
formulas (`![A: $tType, X: A, L: list(A)]: ...`) and explicit type
arguments in every application (`cons(A, X, L)`). The reader marks a
problem TF1 when it meets any of these, and `tools/atp_cli/tff_tf1.c`
translates it, right after parsing, to a problem over the single sort `$i`,
which the rest of the translation prints as FOF. The encoding is the
polymorphic tag encoding of Blanchette, Boehme, Popescu and Smallbone,
"Encoding Monomorphic and Polymorphic Types" (LMCS 2016), with complete type
arguments and the monotonicity calculus of the TF0 translation above:

1. **Type check.** Every application has as many type arguments as its
   symbol has type variables, then terms of the declared argument types
   with the type arguments substituted, and both sides of an equation have
   one type. A symbol without a declaration has TPTP's default monomorphic
   type.
2. **Types as terms.** A type constructor becomes a function symbol of the
   same arity, under its own name unless a symbol of the problem has that
   name; `$i` becomes the constant `ty_i`; a type variable becomes a
   variable, and its `$tType` binder an ordinary binder. The type arguments
   stay as leading arguments: `cons(A, X, L)` keeps its three arguments, so
   `size(a)` and `size(b)` of a symbol `size: !>[A: $tType]: $i` stay two
   constants (`tests/atp/data/tf1/phantom.p`).
3. **Tags.** A variable that is a naked side of a positive equation after
   clausification (read on the formulas as in step 1 of the TF0
   translation) becomes `tag(T, X)`, with `T` its type as a term and `tag`
   one fresh binary function. The types of the tagged variables are kept,
   one per renaming.
4. **Tag axioms.** Every function `f` the formulas apply whose result type
   `T` unifies with a tagged type gets `! [Ts, Xs] : tag(T, f(Ts, Xs)) =
   f(Ts, Xs)`; a tagged type that is an instance of none of those result
   types gets `! [Ts] : ? [X] : tag(T, X) = X`.
5. **Guards.** A binder that can be existential, over a type that unifies
   with a tagged type, is restricted to the fixed points of `tag`, as in
   TF0: `? [X] : (tag(T, X) = X & F)` and `! [X] : (tag(T, X) = X => F)`.

No type is exempt: a problem of one type is tagged too, and a naked
variable whose type is a type variable (`aa(A, A, combi(A), X) = X` in a
Sledgehammer export) makes every function a candidate for a tag axiom.
Record names are kept, so a proof's leaves cite the input's records (with
their translated formulas); the tag axioms are named `tag_1`, `tag_2`, and
so on, and a proof cites them as `introduced(definition,
[new_symbols(definition, [tag])])`.

**Soundness.** Take a model of the problem with the conjecture negated:
each ground type `t` has a nonempty domain `D_t`, each symbol an
interpretation at each tuple of ground type arguments, and type variables
range over the ground types.

1. Reading `tag` as the identity at every type satisfies the tagged
   formulas, the tag axioms and the guards (a guard holds of every
   element).
2. Skolemize and clausify the tagged problem (a Skolem function takes the
   type variables in scope as type arguments). No variable of any type is
   a naked side of a positive equation any more, so every type is
   monotonic, as in the TF0 argument: an element added to `D_t` as a copy
   of an existing one falsifies no clause. Grow every domain to one
   infinite cardinality `k`, at least each `|D_t|` and at least the number
   of ground types.
3. Take a set `U` of size `k`, a bijection from each `D_t` onto `U`, and a
   map `h` from `U` onto the ground types that commutes with the type
   constructors: split `U` into one part of size `k` per ground type, and
   let a constructor `c` applied to elements of the parts of `t1, ..., tn`
   return an element of the part of `c(t1, ..., tn)`. Interpret each symbol
   applied to `u1, ..., un` as type arguments as the symbol at
   `h(u1), ..., h(un)`, carried through the bijections.

By induction on formulas, a formula of the translation under an assignment
has the value of the typed formula with each type variable `A` read as
`h(A)` and each term variable through the bijection of its type; since `h`
is onto, quantifiers over type variables agree too. So `U` is a model of the
translation, and a refutation of the translation refutes the problem: a TF1
conjecture proved through the translation is a theorem.

**No models.** The converse fails: in a model of the translation a type
variable ranges over all of `U`, and an existential one (a type variable of
the negated conjecture, say) can be witnessed by an element that is the
value of no type. So a model of the translation is no evidence for a TF1
model, and FindProof never reports Satisfiable or CounterSatisfiable for a
TF1 problem: the one-element model claim of the FOF front end and a
saturated completion both give up (`g_cli_tf1`). The tag axioms and the
guards keep typed theorems provable (`tests/atp/data/tf1/card_theorem.p`
needs both); soundness does not rest on them.

### Strict replay of erased polymorphic input

For a single original TF1 file and an erased FOF/CNF proof the native
checker can reconstruct an explicitly declared, uninterpreted signature.
It checks all original declarations, type applications, binder scopes
and equality sorts before matching any file leaf. The complete signature
determines fresh constructor names and the two tag passes use every
original formula in its original polarity. File leaves must match by
original name, role and formula up to bound variable renaming.
An uncited hypothesis participates in type checking but cannot be cited
as an axiom. The checker supplies no synthetic file leaves.

The same strict clausal and AVATAR checks used for erased monomorphic
proofs must then validate the refutation. A generated fixed-point
equation must name the fresh binary tag and apply it to an original
function at its declared result type. Every argument is a distinct
universally bound variable in order, and the leading type arguments
are substituted in that result type. This path does not admit
interpreted arithmetic, Boolean terms, existential tag axioms, selected
includes or typed polymorphic proof records. It retains the erased input
limits of 49152 records, 2097152 syntax nodes and arity 16. The pure
TF1 original admits up to 512 active binders and a syntax depth below
512. Binders count towards the node budget. Constructor annotations
extend the depth of the enclosing formula. A nested quantifier may
shadow a term variable. Occurrences must
resolve to the nearest binder with the same spelling. A repeated name
in one list or a shadowed type variable is rejected. Proof terms and
TX1 retain their previous bounds. See `tests/atp/native_tf1_shadow.sh`.

A declaration or axiom repeated across whole-file includes or in
the local file counts once only if its record text agrees after
comment removal. It rejects conflicting records and duplicate names within
one file. See `tests/atp/native_erased_originals.sh`. Unsupported
cases return `Unknown`. Run
`bash tests/atp/native_tf1_erased.sh /absolute/path/to/FindProof`
to check the type, file binding, freshness and inference controls.

## Polymorphism with Booleans (TX1)

The TX1 translation keeps the TF1 type arguments and accepts `$o` as a
term type and as a polymorphic type argument. A formula used as a term is
represented by a value equal to a designated true or false constant.
An `$ite` in term position introduces a function with the type of its
two branches. In formula position it becomes two guarded implications.
A compound condition is named once so nested conditionals stay compact.
A local `$let` definition introduces a typed symbol whose arguments
include its parameters and the term and type variables it captures. The
body of a `$let` in formula position goes directly to clausification as
a formula. Formula binders can quantify over types with `!>[A:$tType]`.

The Boolean domain has exactly two distinct values. To preserve this
domain under erasure, TX1 passes a bound term variable through a sort
guard in every polarity. Each applied function returns a fixed point of
the tag at its result type. Every type has a nonempty domain. For
soundness, embed each original type domain as a subset of a common
untyped universe and interpret its tag as a projection onto that subset.
The guards restrict each quantifier to the embedded domain, and the
generated functions extend the original interpretation on those domains.
As for TF1, this translation reports refutations and suppresses model
claims.

The explicit MePo and SInE attempts select original typed first-order
records before type erasure. Both selectors skip explicit type arguments.
SInE includes equality in its trigger counts. The front end validates every
formula and emits the retained formulas, their generated definitions and
the required type axioms. The MePo premise limit counts original
records even if a premise expands to several clauses. Generated sort,
Boolean, and arithmetic axioms use no premise slots and do not enter the
SInE trigger counts. Exhausting a reduced problem cannot establish a
model of the original input.

## Arithmetic with polymorphism

The reader keeps `$int`, `$rat` and `$real` as separate type terms. It
resolves arithmetic overloads before erasure and evaluates ground
applications with the same evaluator as TFA. The Boolean rules also apply
to arithmetic comparisons used as terms. [TPTP arithmetic semantics](https://tptp.org/UserDocs/TPTPLanguage/ArithmeticSystem.html)

The polymorphic tag guards every term binder in this translation.
Arithmetic theory axioms quantify over the fixed points of the tag for
the corresponding numeric type. Each numeral and arithmetic function
result is a fixed point of its result type's tag. An original model
extends to the translation by extending each arithmetic function to
other arguments with values from its result type. The guards keep the
theory axioms within the original numeric domains. The prover uses
ground evaluation and the guarded axioms for polymorphic arithmetic.

## What is refused

The typed first-order translator reports SZS GaveUp with a diagnostic on
standard error for unsupported input.

| Input | Why |
| --- | --- |
| nested `!>` inside a type | rank 2, outside TF1 and TX1 |
| tuple types (`[$i, $int]` as a sort) | not implemented; tuples in `$let` bindings are read |
| a tuple anywhere but as the value of a tuple binding | not implemented |
| `$`-symbols other than arithmetic, `$ite` and `$let` | not TPTP's |
| higher order: `thf` records | handled separately by the TH0 and TH1 reader in [higher_order.md](higher_order.md) |
| `tcf` bodies other than clauses with optional universal binders | outside the typed clausal form |
| distinct objects (`"..."`) in a tff record | not implemented |
| `cnf` records next to `tff` records | the reader numbers their variables differently |

An ill-typed problem (an argument of the wrong sort, an equation between two
sorts, an undeclared sort, one symbol declared with two types of the same
arity, a term of another sort used as a formula) gives up too, as does an arithmetic symbol
with the wrong number of arguments or on a sort it is not defined on
(`$quotient` on `$int`), a numeral past 64 bits, and a `$let` that defines a
symbol it does not type, types one it does not define, or applies one to the
wrong number of arguments.

## Tests

`bin/test_atp_tff` (`tests/atp/test_atp_tff.c`) checks the translation on
inline problems (which sorts are tagged, the tag axioms, the guards, every
refusal, the arithmetic normal forms, evaluation, axioms and facts, the
decision on conjectures that arithmetic decides and on ones it does not,
the FOOL translation: expansion, formulas split out of atoms and named,
`$ite` and `$let`, simultaneous and tuple bindings, capture, and the TF1
translation: types as terms, type arguments kept, the binary tag, its axioms
and guards, the names of type constructors) and runs
FindProof on the problems of `tests/atp/data/tff/`: typed theorems over two
sorts that need the tags and the guards, a monotonic problem that stays unit
equality, a single-sort problem (Pelletier 55), and the cardinality problem
that must not come out Theorem; on those of `tests/atp/data/tf1/`:
polymorphic theorems (lists through a tag axiom, a polymorphic predicate at
a ground type, one-element list types that need the tag axioms and the
guards), two false conjectures that must not come out Theorem nor be
reported satisfiable (one-element list types beside a two-element type,
which plain erasure proves, and a type-indexed constant, which dropping the
type arguments proves), TX1 problems with formula arguments, Boolean
instances and a polymorphic local definition, false conjectures that
would follow if a Boolean or numeric type constrained the other sorts,
and arithmetic with polymorphism and Boolean let expressions; on those of
`tests/atp/data/tfa/`: arithmetic theorems (ground, existential, over
`$int`, `$rat` and `$real`, through the order and through division, one
decided with an axiom instance whose proof cites the axiom, and four the
wider pass decides: an instance found by matching modulo arithmetic, one
completed by a second pattern, one completed by a literal of the
conjecture and by its smallest terms, and one through a Skolemized
existential axiom, and one whose refutation chains sums the search
evaluates), two false conjectures that must not
be proved (one of them a monotonic function going down, which the wider pass
instantiates), and a satisfiable problem that must not be reported
satisfiable; and on those of `tests/atp/data/txf/`:
FOOL theorems (`$o` variables, the two-value pigeonhole, predicates and
formulas as arguments, `$ite` under arithmetic, `$let` shadowing, swapping
and capture), and two false conjectures that must not come out Theorem,
one of them a one-element sort beside `bool` that plain erasure proves.
It also draws random sets of integer and real facts that hold for constants
of fixed values, and requires that the strict checker never refutes one:
`bin/test_atp_tff --arithmetic-facts [FIRST COUNT]` runs other sets, or more
of them.
`bin/test_atp_tff --erase file.p` prints a problem's translation.
