# Higher-order input (TH0 and TH1)

`bin/FindProof` reads TPTP's monomorphic higher-order form (TH0: `thf(...)`
records with simple types, lambda terms and application) by encoding it in
typed first-order form (TF0) and handing the result to the typed reader of
[typed_first_order.md](typed_first_order.md), which erases the sorts and runs
the FOF pipeline. No later stage sees a lambda term or a higher-order
variable. The encoding is the classic one that Sledgehammer (Meng and
Paulson) and early Leo-III used with first-order provers: definitions
unfolded, an application symbol per function type, lambda lifting, and the
extensionality axioms.
It is sound and incomplete: a proof of the encoding is a proof of the
problem, and a problem whose proof needs a lambda term that the problem
does not contain (higher-order unification) is not proved.

The code is `tools/atp_cli/thf_read.c` (the reader) and
`tools/atp_cli/thf_encode.c` (the encoding); `tools/atp_cli/main.c` calls
`thf_encode` on the preprocessed text (includes spliced, comments dropped)
when the problem holds a `thf(` record, in place of `tff_erase`, which
`thf_encode` calls on its own output.

## Higher-order witnesses

Before translating to first-order clauses, the default in-process portfolio
can prove an existential conjecture by exhibiting functions of the required
types. For example, suppose `one` denotes the Church numeral
`^ [F:$i>$i,A:$i] : (F @ A)`. The substitution `N := one` makes

```tptp
thf(goal,conjecture,
    ? [N:($i>$i)>$i>$i] :
      ! [G:$i>$i,B:$i] : ((N @ G @ B) = (G @ B))).
```

an identity. The same choice for `N` must work in every conjunct. The
search enumerates tuples of declared constants of exactly the bound
types, expands their acyclic definitions and reduces beta and eta
redexes. It compares normal abstractions at fresh arguments.

The proof stays in THF. It cites the original type declarations, the
definitions reached by the substitution and the conjecture. The negated
conjecture is a parent of the instantiation step, which records each
binding as `bind(N,$thf(one))`. The last step derives `$false` from the
instantiated negation and the cited definitions. The strict and native
checkers read the tuple once from that certificate. They reconstruct
the typed instance from the source, require the exact canonical
records, then use the independent macro normalizer and compare the
result modulo renaming of bound variables. An edited binding with a
matching but false instance still fails replay.

The witness and finite interpretation searches together take at most
2% of the remaining budget and at most 180 ms. Both require the default
higher-order settings and at least one second remaining. Witness search
accepts a monomorphic input of at most 32 KiB and 96 records with at most
four leading existential variables, at least one of function type.
It tries up to 128 tuples with depth and work bounds.
An unsupported input, a failed search or an exhausted limit returns
control to the other strategies. None can certify a model by exhausting
these choices.

See `tools/atp_cli/thf_witness.c`, `tools/atp_cli/pc_thf_witness.c`
and `tests/atp/atp_inproc_thf_witness.sh`.

## Direct finite interpretations

The default in-process portfolio can also establish `Satisfiable` or
`CounterSatisfiable` on monomorphic THF. This search shares the witness
pass's time allowance and reads the complete original input, including
up to four leading whole-file includes. The same 32 KiB and 96 record
bounds apply after expansion. Premise selection cannot justify a model.

For example, the following conjecture is false on two individuals. Take
`p` to hold of `a` alone. The assignment `Q := p` refutes the universal
claim that every predicate has the same value on both individuals.

```tptp
thf(at,type,a:$i).
thf(bt,type,b:$i).
thf(pt,type,p:$i>$o).
thf(pos,axiom,p @ a).
thf(neg,axiom,~ (p @ b)).
thf(goal,conjecture,! [Q:$i>$o] : ((Q @ a) <=> (Q @ b))).
```

Each base sort has one to four elements. The search tries equal
cardinalities and then varies one sort at a time with the rest singleton.
Booleans always have two values. In an arrow type `A > B`, all functions
from `A` to `B` are present. For the example there are four predicates,
including the empty and universal predicates. Function equality compares
complete tables. A table is an integer in base `|B|` whose lowest digit
is the result at argument zero.

The solver in `tools/atp_cli/thf_model.c` uses the in-process conflict-driven
clause learning solver to propose tables for primitive symbols. It interprets
applications with closures and tracks which table cells a failing formula
reads. A blocking clause excludes those values together. The next assignment
may change any cell. A definition denotes the value of its right-hand side.
All definitions must be acyclic, even if the conjecture never uses them.

The search caps table codes at 65,536 possible values and tries at most
2,048 assignments per size tuple. A larger function space still denotes
all functions. The search may try a constant function there, or establish
an existential or refute a universal with a particular value. It cannot
declare an enumeration of that space complete. Resource exhaustion gives
control back to the other strategies.

A candidate must pass a separate evaluation of every original axiom and
the falsity of the conjecture, if present. This evaluator unfolds definitions,
normalizes applications and uses numerical tables without the closure
evaluator or a search. The `FiniteModel` records give typed domain closures,
pairwise distinctness and the symbol interpretations. A function used as
an argument has a name and a complete table of its own. The first domain
declaration carries the source, sort sizes and table codes. `FindProof --check`
recovers the assignment from these fields, reruns the numerical evaluation
on the source and checks the printed interpretation against the assignment.

`tests/atp/test_atp_thf.c` compares both evaluators with direct calculations
on two and three elements. `tests/atp/atp_inproc_thf_model.sh` exercises
higher-order arguments, includes, non-Boolean sorts, failed proofs and
tampered certificates, including a consistent change to a table and its code.

## First-order refutations with retained definitions

The default in-process portfolio tries a smaller translation before
full unfolding on inputs with at least 24 definition fields. It uses
up to 5.5% of the remaining wall time, capped at 0.9 seconds. It skips
this pass on budgets below a second, explicit lanes and nondefault
higher-order settings.

`th_unfold_plan` unfolds predicates that take functions or Booleans,
logical aliases and predicates defined by equality or negation. Other
definitions remain equations. For example, a definition
`id = (^ [Y:$i] : f @ (f @ Y))` becomes `! [Y] : id(Y) = f(f(Y))`.
This lets superposition use a short rewrite even when expanding a chain
of definitions would exceed the node limit.

After normalization and pointwise expansion of function equalities,
only fully applied functions and predicates over individuals remain.
The pass requires a monomorphic input, an unfolded definition and one
first-order conjecture. It may discard higher-order premises. A
refutation of this weaker premise set also refutes the full set with
the same negated goal. A model of the subset proves nothing about the
omitted premises. Unless the search produces a refutation, the portfolio
discards its state and loads the original input under the same deadline.

For strict replay, `tools/atp_cli/pc_thf_projection.c` reads the typed
original and checks each cited record's name, role and formula. It
expands the definitions independently and matches the exact first-use
order in `definition_unfolding`. A retained definition needs no unfolding
annotation of its own unless it uses another expanded definition. The
matcher checks bound variables, individual argument types, equality and
the single goal. The ordinary first-order checker then replays the
remaining inferences, including Skolemization and the final contradiction.

This check accepts up to 512 proof records and an original of up to
256 KiB and 1,024 records, with up to four leading whole-file includes.
It requires a cited retained definition or a larger source with eligible
predicate definitions. A proof that needs only the unchanged conjecture
can omit all definition records. On sources of at most 96 records without
a retained definition, replay uses the existing small typed profiles. A failed projection check preserves
the limits of those profiles.

`tests/atp/atp_inproc_thf_projection.sh` exercises both success and
fallback. `tests/atp/native_thf_projection.sh` covers direct and included
sources and rejects changed types, citations, roles, goals and inferences.

## Strict certificate replay

`FindProof --check` can verify certificates from the classic encoding
with one unary predicate-object type over one tagged equality sort.
The checker matches the encoded leaves to their original typed formulas
with binder-aware comparison. It checks equality and negation comprehension,
the tag constraints, each scoped Skolem tuple and fresh AVATAR definitions.
Each tuple must arise from a checked axiom, definition or negated conjecture, with
exactly its declared fresh symbols. A predicate extensionality axiom
compares two predicates on tagged elements of the domain. The checker
reconstructs that axiom and the constant predicates on both truth
values. It also accepts the function tag's fixed points on the constant
predicates, on negation and on equality; each holds when every tag is
the identity, and the sort erasure states one for every function of the
sort, so a proof may cite any of them. A split definition may name a
disjunction of checked literals, since it only abbreviates a closed
formula over checked symbols.

Clausal replay checks the cited pivots, equality rewrites and the exact
union of inherited split assumptions. Vampire-order superposition can
replace the same instance across the target clause
(`Inferences/Superposition.cpp:378-413`), and a binary inference may
cite one clause twice: superposition of a clause into itself renames the
two copies apart. The checker verifies the final
Boolean conflict on the cited AVATAR clauses. For ordinary higher-order
inputs, the checker enumerates assignments to at most 12 split names.
Larger conflicts with up to 128 cited clauses and 128 names use bounded
conflict-driven clause learning. Only authenticated split names occur
in that Boolean problem. A satisfiable or unfinished search leaves the
certificate unverified.

A negated split name can also yield the complement of its checked ground
definition. In a first-order encoding, a final resolution after such a
split must cite two complementary, unifiable units with no outstanding
split assumptions. Every preceding step still needs replay. No
saturation run discharges a missing step. Unsupported encodings and
inferences return `Unknown`. The checker allows a positive conjecture
only as the source of its checked negation.

`tests/atp/native_thf_replay.sh` exercises the captured `NUM636^1` proof.
`tests/atp/atp_inproc_thf_order.sh` varies passive selection and inference
generation separately on that input. Its factoring step uses a single
acyclic substitution for two same-sign predicate literals and every
surviving literal of their parent clause.

On `NUM705^1`, two unary predicate abstractions share a body. One
takes a predicate parameter and the other specializes it to a constant.
The checker reconstructs both lifted definitions from the original
binders and checks the exact specialization equation. A `lambda_instance`
record names the encoder's typed definitions even when their records
are absent from the printed proof. Both names must match, in order,
without a proof record shadowing either one. The emitted definition
and every cited source formula must also match. See
`tests/atp/atp_inproc_thf_lambda.sh`.

For fully applied first-order symbols, the checker accepts a proof
without predicate objects or tag helpers when all original bindings
match the same erasure. The equality sort is unique and no variable can
appear as an unguarded equality side. A closing resolution step must cite
two complementary unifiable units. `tests/atp/atp_inproc_ac_cancel.sh`
checks that path on `NUM741^1` with its two original product laws.

When a monomorphic THF input uses only fully applied first-order symbols
and no built-in equality, the checker accepts its direct untagged erasure.
It validates universal and existential binders over individual sorts and
matches each original citation before checking its derived clauses. A
product of the inhabited source sorts supplies a domain for the erasure.
Each symbol reads arguments from the projections specified by its type.
`tests/atp/native_thf_eqfree.sh` exercises the retained `NUM728^1` and
`SYO081^5` certificates and changes source types, binders and cited parents.

A conjecture can also compare one monomorphic function constant to itself.
The checker binds that exact typed value to an opaque constant and verifies
the cited negation, clause formation and closing reflexive disequality.
This profile requires a sole original conjecture and admits no application
of the function value. `tests/atp/native_thf_reflexive_value.sh` checks the
retained `SYO389^5` certificate and changes the source and closing citation.

`tests/atp/native_thf_replay.sh` also checks `NUM816^5` over `$i`. For a
conjecture with unary predicate definitions, the checker reads the
original typed equations and substitutes each applied definition once,
renaming binders to avoid capture. The list in `definition_unfolding`
must match the order of use. Cycles, missing citations and unmatched
equations leave the proof unverified. A witness from the conjecture
requires its checked negation before normalization and Skolemization.

Standalone THF originals are indexed up to 96 KiB and 384 records. The
existing standalone replay profiles retain their smaller bounds. Checked
source reconstruction admits up to 96 records, or up to 288 records
for standalone tagged set inputs with a typed Boolean-to-individual
constructor. In that profile the constructor accepts only the two
literal Boolean values after bounded normalization. Unsupported
formulas continue to receive `Unknown` after indexing. An explicitly applied negation
`(~) @ P` is indexed as the same typed formula as `~ P`.

The checker can also read a leading list of up to four whole THF includes.
It caps the expanded original at 16 KiB and 96 records. It reconstructs
each cited axiom and conjecture by expanding its typed definitions in their
recorded first-use order, then applying capture-free beta and eta reduction.
The resulting formulas must fit the equality-free direct erasure profile.
`tests/atp/native_thf_modal.sh` checks the retained `SYO455^2` proof against
its two included axiom files, including its dependent seriality witness.
The same source reconstruction checks standalone THF files with modal
definitions cited by several proof leaves. `tests/atp/native_thf_modal_standalone.sh`
checks the retained `PRO029^16` proof and its cited axiom and definition
bindings.

For the same included-source profile, definitional CNF is reconstructed
as a group from the cited Skolemized formula. The checker verifies each
fresh predicate's owner and arity before checking AVATAR definitions
that mention it. Nullary predicates in that signature participate in
ordinary resolution. Split assumptions still require their own checked
definitions and the exact cited final conflict. The retained `SYO462^2`
certificate and mutations are in `tests/atp/native_thf_modal_split.sh`.

An included conjecture may introduce fresh predicates for its leading
universally bound predicate variables. Each claimed name matches one
original binder in order, at the predicate's original arity. The checker
binds the resulting conjecture and checks that uses of these predicates
descend from its cited negation or an authenticated abstraction. `tests/atp/native_thf_modal_leading.sh`
checks the retained `LCL592^1` certificate and rejects changed claims,
name collisions and uses outside the negation's descendants.

Included axioms can quantify over unary predicates on `$i`. The checker
matches applications to their original typed binders using a reserved
`app_i_o` projection. A proof may introduce one fresh predicate value
whose application has a body copied from the normalized typed
conjecture. The checker requires exactly one free individual in that
body, preserves its binding during the match, and checks sole ownership
of the new symbol before replaying its consequences.
`tests/atp/native_thf_modal_app.sh` checks the retained `SYO886^9` proof,
including mutations to the abstraction, original, and final resolution.

In the direct erasure profile, a predicate can take up to three Boolean
arguments. The checker reconstructs each true and false case in source
argument order, checking both guards and the corresponding truth values
of the lowered application. The two truth values are reserved names in
the erased signature. `tests/atp/native_thf_bool_arguments.sh` checks
`SYO368^5` and changes to its arguments, source, and AVATAR conflict.
The tagged variant checks equality over one scalar sort. It matches
negative raw equality through the typed projection and checks each
function's declared result sort before authenticating a tag identity.
`tests/atp/native_thf_bool_tagged.sh` exercises the retained `NUM730^1`
proof, including equality resolution and a larger cited AVATAR conflict.
Its demodulation records use the same cited projection identity at two
independently matched ground equality endpoints. The larger tagged Boolean
conflict uses bounded conflict-driven clause learning on its checked split
clauses. The test removes one essential cite and checks that the rest are
satisfiable.

A direct erasure profile supports scalar constructors with unary predicate
arguments on `$i`. The checker reconstructs application and constructor
arguments from the typed source and checks that negative universal
predicate binders use the matching predicate carrier guard. The two
projection symbols are reserved. Bounded macro normalization evaluates
Boolean quantifiers by substituting the two truth values with separate
binder scopes, then folds the resulting constants.
`tests/atp/native_thf_set_predicate.sh` checks the retained `SEU510^2` proof
against the original set definitions and equivalent Boolean formulations.

For a standalone conjecture with fresh leading predicates, the checker
can bind unary predicate quantifiers over one named carrier. It checks
the application projection and fixed-point guards against that carrier
and requires fresh predicate names distinct from all generated symbols.
Verified AVATAR definitions may use the predicates as conservative
extensions. Downstream factoring and the final conflict are checked from
cited parents. `tests/atp/native_thf_leading_carrier.sh` exercises the
retained `SEV148^5` certificate.

The checker also supports a standalone conjecture with an existential
binary relation over unary predicate values on `$i` and two closed
predicate lambdas. It reconstructs the lambdas from the typed source and
checks their defining formulas, carrier tag identities, and the curried
helper for typed predicate equality. `tests/atp/native_thf_relation_carrier.sh`
checks the retained `SEV084^5` proof and changes to those bindings.

A separate Boolean-value profile checks the two cited originals of an
application with type `$i > $o > $o`. It checks the scalar argument and
each curried application endpoint in both truth branches. A named
Boolean guard is accepted only when its unique defining record matches
the entire ground Boolean argument of the cited axiom. The standalone
original is still indexed and type-checked within the input bound.
`tests/atp/native_thf_bool_value.sh` checks the retained `CSR119^2`
certificate against its 279-record original, with the ordinary proof
step cap and closing-clause checks.

The tagged set proofs check each scalar variable against the guard
required by its quantifier and polarity. A curried binary predicate
must match both applications. In `SEU515^1`, the constructor `lam1(ff)`
represents the constant false predicate. In `SEU615^1`, the nullary
`lam1` represents the constant true predicate. The latter input also
uses both Boolean arguments of `prop2set`. Every generated symbol must
be fresh. A definition list must match first use, including order.

The larger profile permits up to 144 definitions, 65536 expansion
steps, matrix depth below 192 and 64 named Skolem witnesses. The
ordinary limits remain in force for other inputs. Signature checking
walks the universal prefix iteratively and charges each binder to the
node budget. Binary resolution checks equality in both orientations,
including the remaining clause under the same substitution. The
`SEU615^1` proof needs 62 witnesses. Its final refutation cites three
clauses over two split names. See `tests/atp/native_thf_tagged_set.sh`
and `tests/atp/native_thf_large_set.sh`.

## Rank-one polymorphism

For a standalone proof with an explicit `type_instantiation` annotation,
the strict checker matches each citation to the complete name and role
of a typed schema. It reconstructs concrete instances and definitions,
binds lifted lambda values at their original binders, and checks each
curried application and Boolean branch. Only matched premises enter
first-order replay. The profile admits up to 32768 input nodes, one
million generated nodes and 512 proof records. See
`tests/atp/native_thf_rankone_index.sh` for `SEV507^1` and
`tests/atp/native_thf_rankone_lifts.sh` for `DAT133^1` and `ITP052^2`.

The TH1 reader accepts `!>` signatures, outer universal type binders,
type constructors such as `list: $tType > $tType`, and explicit type
arguments such as `id @ (list @ $i) @ X`. A polymorphic definition
`id = (^ [A: $tType, X: A] : X)` is read as a type-universal equation.
Equality, quantifier and choice constants accept explicit type arguments.
[TPTP THF examples](https://tptp.org/Seminars/TPTPLogicLanguages/THF.html)

`tools/atp_cli/thf_mono.c` turns the schemata into simply typed records
before the usual encoding. Each closed constructor application has its
own sort. Each polymorphic constant has its own symbol at each tuple of
types. A use of a symbol at concrete types triggers instances of axioms
that mention it at matching types. When a match leaves variables open,
the pass tries types already in the problem. A type-universal conjecture
uses fresh, arbitrary types. Generated axiom leaves cite their original
input names with `type_instantiation` in their useful information.

The pass explores up to four rounds and generates up to 48 instances
per axiom and 4,096 in total. Universal instantiation preserves soundness
of refutations. The bounds and the choice of type tuples can leave a
needed instance out. This rank-one pass cannot certify a model.

## The reader

The reader types every term as it reads it. Types are `$i`, `$o`, the
declared types (`t: $tType`) and function types `A > B` (right
associative). Constants must be declared; a binder without a type binds a
`$i` variable. A connective used as a term is expanded to the lambda term it
denotes, applied to the arguments it has: `(&) @ A` reads
`^ [Y: $o] : (A & Y)`, `(~)` reads `^ [X: $o] : ~ X`, `(=) @ A @ B` reads
`A = B`, `!! @ F` reads `! [X: t] : (F @ X)` and `?? @ F` reads
`? [X: t] : (F @ X)`. An ill-typed term (an argument of the wrong type, an
equation between two types, a connective over a non-Boolean) gives up.

## The encoding

First, **definitions are unfolded.** A record of role `definition` that
equates a constant `c` with a term `t` not mentioning `c` (`c = t`, or
`c <=> t` for a Boolean `c`; the first such record for `c`) is substituted
into every other record and dropped; definitions that mention one another
unfold in turn. TPTP's TH0 problems define most of their notions this way
(`subset`, `union`, a Leibniz equality), and a proof that had to find the
definition among the axioms and rewrite with it would spend most of its
search there. A record that changed keeps its `file()` source in the proof
and names the definitions it took in its useful information:
`file('P.p', goal), [definition_unfolding([subset_def])]`. When the
unfolded terms pass the node cap below (definitions that each use the last
twice double at every level), the encoding starts over with the
definitions kept as axioms.

Then on each record, in this order:

1. **Beta-eta normal form.** Beta reduction substitutes with every binder
   renamed, so no variable is captured. A term past 4,000,000 nodes gives
   up.
2. **Equations.** An equation of type `$o` becomes an equivalence. An
   equation of a function type with a lambda term on one side becomes the
   equation of both sides applied to a fresh variable, under `!`, repeated
   while a side is a lambda term. A definition `c = ^ [X, Y] : t` so reads
   `! [X, Y] : (c @ X @ Y = t)`.
3. **Lambda lifting.** Every lambda term left, `^ [Xs] : t` with free
   variables `Ys` (in order of first occurrence), becomes `lamN @ Ys` for a
   fresh constant `lamN`, defined by the axiom
   `! [Ys, Xs] : (lamN @ Ys @ Xs = t)` (`<=>` when `t` is a formula), its
   inner lambda terms lifted first. Two lambda terms of one shape (equal up
   to the names of their bound and free variables) share one constant. When
   the body of one is another's with its free variables `Ys := ts` (no `t`
   mentioning a bound variable, some `t` not a variable: an instance that
   only identifies free variables, QUA004^1's `lam7(X) = lam5(X, X)`, costs
   that problem its 2.9 s proof as a rewrite rule), the encoding adds
   `! [Zs] : (lamJ @ Zs = lamK @ ts)`, `Zs` the free variables of `lamJ`,
   cited as `inference(lambda_instance, [status(thm)], [lamJ_def,
   lamK_def])`; at most 256. Lifting alone keeps the two apart: ITP132^1's
   conjecture holds `^ [X] : (times @ (p @ X) @ X)` and an axiom
   `^ [X] : (times @ (P @ X) @ X)`, and only the equation `lamJ = lamK(p)`
   lets them unify (`lam_instance.p`; `lam_instance_false.p` holds a pair
   that matches only by capturing the bound variable, and gets none).
4. **Sorts and application.** `$i`, `$o` and the declared types are TF0
   sorts as they are. A function type `A > B` becomes a fresh sort `fn_A_B`
   (`fn_i_o` for `$i > $o`), and application at that type a fresh symbol
   `app_A_B` of type `fn_A_B * A > B`, a predicate when `B` is `$o`.
5. **First-order symbols.** A constant that every occurrence applies to at
   least `m` arguments becomes a first-order symbol of arity `m`, applied to
   the rest through `app`: `r: $i > $i > $o` always applied to two arguments
   is the predicate `r(X, Y)`, and `f: $i > $i` used once as a value is the
   constant `f` of sort `fn_i_i`, everywhere, with `f @ a` written
   `app_i_i(f, a)`.
6. **Extensionality.** Each function sort in use gets functional
   extensionality,
   `! [F, G] : ((! [X] : app_A_B(F, X) = app_A_B(G, X)) => F = G)`
   (`<=>` for a predicate type).

Booleans in term position (a formula as an argument, a `$o` variable, an
`app` of a predicate type inside a term) stay in TF0's Boolean extension
(TX0), which `tools/atp_cli/tff_fool.c` translates: `$o` there is a sort of
exactly the two elements `tt` and `ff`, so equivalent formulas are equal,
which is Boolean extensionality. The record names are kept, so a proof
cites the input's records (with their encoded formulas) as `file(...)`
leaves, as for TF0; a lifted lambda term's definition is cited as
`introduced(definition, [new_symbols(definition, [lamN])])` and an
extensionality axiom as `introduced(theory_axiom, [])`. Since the
monotonicity translation then tags every function sort (functional
extensionality bounds its cardinality), each sort `fn_A_B` gets its tag
axioms too.

### Why lambda lifting

The alternative is the combinators S, K, B, C and I, which translate every
lambda term to applications of a fixed set of constants. Lifting keeps a
proof readable (each lambda term is one named definition, cited where it is
used, instead of a combinator term several times its size), and it adds one
axiom per lambda term the problem holds instead of a family of combinator
axioms per type, which a monomorphic encoding would need for every
combination of types: the search stays smaller. What the combinators would
add is a form of comprehension, terms for lambda terms the problem does not
contain; the plain encoding has none of it, so a higher-order variable is
instantiated only with terms the problem already holds. The comprehension
option below adds a small, fixed part of it.

### Choice binders

The monomorphic binder `@+ [X: A] : P` becomes the application of a
choice function to `^ [X: A] : P`. The usual lambda lifting handles the
predicate and its free variables. For each type `A` at which the input
uses choice, the translation creates one fresh function
`choice_A : (A > $o) > A`. Its first-order encoding adds the typed
axiom

```text
! [P: fn_A_o, X: A] : (app_A_o(P, X) => app_A_o(P, choice_A(P)))
```

This axiom says the result satisfies the predicate whenever the
predicate has a witness. An empty predicate leaves the result
unconstrained. The refutation marks the generated axiom with
`introduced(axiom_of_choice, ...)`.

### Definite description

The binder `@- [X: A] : P` lifts its predicate the same way. The explicit
type applications `@@- @ A` and `@@+ @ A` give the corresponding
operators at type `A`. These type arguments can be specialized by the
rank-one TH1 translation.

Definite description uses a separate fresh function per type. Its
axiom makes the function return the unique object satisfying the
predicate.

```text
! [P: fn_A_o, X: A] :
    ((app_A_o(P, X) & ! [Y: A] : (app_A_o(P, Y) => Y = X))
        => description_A(P) = X)
```

If there are no witnesses or several witnesses, the axiom leaves the
result unconstrained. `TFindProof["TPTP" -> text, ..., Method -> "Clausal"]`
uses this encoding in the Wolfram Kernel.

### Comprehension (`THVM_ATP_THF_COMPREHENSION`)

A conjecture like `? [F: $i > $i > $i] : ! [X, Y] : (F @ X @ Y = X)`, or a
proof that instantiates a predicate variable with `^ [Z] : ~ (Q @ Z)`, needs
a lambda term the problem does not hold. With the option on, every function
type in use gets constants for the lambda terms such proofs most often
need, each defined like a lifted lambda term (and cited the same way):

| Constant | Denotes | For |
| --- | --- | --- |
| `k_A_B(Y)` | `^ [X: A] : Y` | every used `A > B` |
| `i_A_A` | `^ [X: A] : X` | every used `A > A` |
| `kc_..` | `^ [Y: B, X: A] : Y` | every used `B > A > B` |
| `not_A_o(P)`, `and_A_o(P, Q)`, `or_A_o(P, Q)` | `^ [X] : ~ (P @ X)`, `^ [X] : ((P @ X) & (Q @ X))`, `^ [X] : ((P @ X) \| (Q @ X))` | every used `A > $o` |
| `eq_A_o(Y)` | `^ [X: A] : (X = Y)` | every used `A > $o` |
| `eqr_..` | `^ [X: A, Y: A] : (X = Y)` | every used `A > A > $o` |

Each denotes a lambda term, which every Henkin model interprets, so the
soundness argument below covers them like any lifted lambda term. The
constants grow the problem by a few axioms per function type, which slows
the search where they are not needed: on a sample of 300 TH0 problems at
60 s on one core (before definitions were unfolded), turning them on
everywhere gained 6 problems and lost 5 (proofs of 0.1 s among them). So they race as a lane of their own,
`thf-comp` (`--thf-comprehension=2`, which exits at once on input without
`thf(` records), with two slices of the one-core sequence (`SEQ_REST`, 1 s
and 4 s at a 120 s wall), while every other lane runs the plain encoding.

### Abstractions of the conjecture's formulas (`THVM_ATP_THF_ABSTRACTIONS`)

Closure and induction arguments instantiate a predicate variable with a
formula the conjecture states of some of its variables: `abs_closure.p`
(after SEV074^5) needs `P := ^ [U, V] : ((r @ U @ V) | (U = V))`, its
conclusion abstracted over `X` and `Y`; an induction instantiates the
induction predicate with the conclusion's atom abstracted over its variable
(`abs_induction.p`, after ANA129^1). With the option on, every subformula
`psi` of the conjecture (an atom, an equation, a negation, a binary
connective or a quantifier), every type `A1 > ... > An > $o` (`n <= 3`) of
a bound variable and every choice of distinct free variables
`X1, ..., Xn` of `psi` of those types give a symbol `absK` of arity `m`,
defined by `! [Ys, Xs] : (absK(Y1, ..., Ym) @ X1 @ ... @ Xn <=> psi)` for
the other free variables `Ys` of `psi`; one per shape, at most 64, none for
an atom `h @ ... @ X1 @ ... @ Xn` (its abstraction is `h`). Each denotes the
lambda term `^ [Ys, Xs] : psi`, so the soundness argument covers it like a
lifted lambda term. With the option off the encoder still counts them
(`g_thf_nabs`). For a problem with a variable of function type and at
least one abstraction, the in-process portfolio runs the main phase's
plain superposition lanes (`FOF_SUP_SCHEDULE`, 0.06 of the wall) on the
encoding with the abstractions instead, after the other main-phase lanes,
so the partial-application and comprehension phases start no later (the
wall of a hard problem ends within them, and a comprehension-phase proof
near the wall, ALG267^1's or SYO881^1's, is lost to any delay). Each lane
finds some witnesses in under 0.25 s (ANA129^1, SEV074^5, SEV260^5,
SEV384^5), and the wall that every later lane leaves by saturating goes to
the same lanes on that encoding (on a loaded machine, SEV074^5 otherwise
gives up at 10 s of 15). They run without the comprehension constants, which swamp
ANA129^1's search; added to the comprehension phase's encoding, they cost
SEV124^5, SEV129^5, ALG251^3 and LCL715^1 their 9 to 11 s proofs.

### Higher-order Skolem functions and partial applications (`THVM_ATP_THF_PARTIAL`)

Clausal form makes a Skolem function a first-order symbol, and the encoding
gives a constant that is always applied the arity of its fewest arguments,
so neither is a value of a function sort. A witness built from them is out
of reach: `(! [X] : ? [Y] : (r @ X @ Y)) => ? [F: $i > $i] : ! [X] :
(r @ X @ (F @ X))` (SYN996^1, `ho_skolem.p`) needs `F :=` the Skolem
function of the antecedent, and a predicate variable that must be `q`
(`partial_app.p`) needs `q` as a value of `fn_i_o`. With the option on, two
steps run before the arities are computed:

1. Higher-order Skolemization (`th_hosk`). An existential that clausal form
   would Skolemize (a `?` at positive polarity or a `!` at negative
   polarity, the conjecture counted negated) becomes a fresh constant
   `thf_sk_N` applied to the variables of its scope that occur in its body,
   when that constant or one of its partial applications has the type of a
   variable bound somewhere in the problem. The record's proof leaf adds
   `[new_symbols(skolem, [thf_sk_N])]` to its `file()` source.
2. Partial applications (`th_put_partials`). A constant `c` of arity `m`
   (the Skolem functions and lifted lambda terms included) whose application
   to `k < m` arguments has the type of a bound variable gets the symbol
   `c_pak` of arity `k`, defined by
   `! [X1, ..., Xm] : (c_pak(X1, ..., Xk) @ ... @ Xm = c(X1, ..., Xm))` (an
   equivalence at result type `$o`) and cited as `introduced(definition,
   ...)`; at most 256 of them.

The new symbols and axioms slow the search where no witness needs them
(turned on for every lane, they cost SEU674^1 its 6 s proof at a 15 s
wall). So the in-process portfolio (`tools/atp_cli/tptp_portfolio.c`)
runs them as a phase of their own for a THF problem with a variable of
function type, after the main phase and before the comprehension phase,
and FindProof has them as the lane `thf-partial` (sup-vamp with
`--thf-partial=2`, which exits at once on input without `thf(` records).
Whatever wall the in-process phases leave goes to the plain encoding
under the SInE superposition lanes (`FOF_SUP_VAMP_SINE` in
`tools/atp_cli/fof_split.c`).

### Opening attempts

A proof that needs a later encoding is usually short once that encoding is
loaded, but the phases above reach it after several seconds. Below 1,000
clauses the default in-process schedule therefore opens with a few lanes in
each encoding that applies, each for at most 0.0034 of the wall (50 ms at
15 s). The plain encoding comes first, then the abstractions, the partial
applications and the comprehension constants. The last three need a
variable of function type, the abstractions also an abstraction to define
and the partial applications a new symbol. Only a refutation can end this
round. Afterwards the plain encoding is loaded again and the phases run as
before.

On 420 TH0 theorems outside the CASC selection (15 s, both builds at the
same time) the shared proofs went from 61.4 s to 19.5 s. One problem
differed, GRA119^1, whose proof ends within 0.03 s of its slice and comes
and goes on either build. `tests/atp/atp_inproc_thf_open.sh` checks the
encoding that proves each of five fixtures, that a countersatisfiable
input keeps its answer and that the search continues when the round fails.

## Why it is sound

TPTP's THF semantics is Henkin semantics with extensionality. Take a Henkin
model `M` of the problem: a nonempty domain `D_A` for each type, the domain
`D_o` of the two truth values, each `D_(A > B)` a set of functions from `D_A`
to `D_B` that holds the denotation of every lambda term under every
assignment. Unfolding keeps `M` a model: a definition `c = t` holds in `M`,
so replacing `c` by `t` in another record keeps that record's truth value,
and dropping a record only adds models. Each step of the encoding then
keeps a model:

1. Beta and eta conversion preserve denotations in every extensional Henkin
   model.
2. An equation of type `$o` is an equivalence over two truth values, and
   under functional extensionality `s = t` at a function type holds exactly
   when `s @ X = t @ X` for every `X`.
3. Interpret `lamN` as the function that maps the values of `Ys` to the
   denotation of `^ [Xs] : t`; it is in the domain because `M` denotes every
   lambda term under every assignment, and the definition axiom holds by beta
   conversion. Shared constants are interpreted once, since terms of one
   shape denote the same function of their free variables.
4. Interpret the sort `fn_A_B` as `D_(A > B)` and `app_A_B` as application.
5. Interpret the first-order symbol `c` of arity `m` as the map from
   `m` arguments to the denotation of `c @ X1 @ ... @ Xm`.
6. Functional extensionality holds since the elements of `D_(A > B)` are
   functions.
7. For each choice type, interpret the fresh function by that type's
   choice operator in the TH0 model. Its witness axiom then holds.
8. Interpret a higher-order Skolem function `thf_sk_N`, for the
   existential `? [Y] : P` with scope variables `Xs`, as the denotation of
   `^ [Xs] : (@+ [Y] : P)`: it is in the domain because `M` denotes every
   lambda term over its choice operators, and it picks a witness wherever
   one exists, so the Skolemized record keeps its truth value. This step
   needs choice, which TPTP's THF semantics has (SYN996^1 is rated Theorem,
   and CounterSatisfiable without choice).
9. Interpret a partial application `c_pak(X1, ..., Xk)` as the denotation
   of `c @ X1 @ ... @ Xk`; its definition then holds by application.
10. A lambda-instance equation `lamJ @ Zs = lamK @ ts` holds: by step 3 its
    sides denote `^ [Xs] : bodyJ` and `^ [Xs] : bodyK[Ys := ts]`, the same
    term because no `t` mentions an `Xs`.

So `M` gives a model of the TF0 encoding, in which `$o` is two-valued as
FOOL requires, and the typed translation of
[typed_first_order.md](typed_first_order.md) preserves models of TF0 and
TX0. A refutation of the final FOF problem therefore refutes the TH0
problem: the SZS status Theorem (or Unsatisfiable, for a problem without a
conjecture) is sound.

The converse fails: a first-order model of the encoding need not come from
a Henkin model (the elements of `fn_A_B` need not be functions, and no
lambda term absent from the problem need have a denotation).
`g_cli_thf` (set by `thf_encode`) turns a saturation into GaveUp and stops
the one-element model claim, as `g_cli_tfa` does for arithmetic. Only the
[direct interpretation](#direct-finite-interpretations) of the original
typed problem can return a higher-order model.

## What is refused

These inputs give up (SZS GaveUp, with the reason on standard error):

| Input | Why |
| --- | --- |
| existential type quantifiers, type quantifiers inside a term, higher-rank types | outside the rank-one encoding |
| `(=)`, `!!` or `??` with no argument | their type is unknown |
| products, sums, tuples, `$ite`, `$let`, sequents | not TH0 |
| numbers, distinct objects, arithmetic types (`$int`, ...) | not implemented |
| `thf` records next to `fof`, `cnf` or `tff` records | not implemented |
| a beta normal form past 4,000,000 term nodes | too large |

## Tests

`tests/atp/test_atp_thf.c` checks the encoding of small problems and
FindProof's status on `tests/atp/data/thf/`: theorems that need application
of a variable (`apply_var.p`), a lambda term (`lambda_lift.p`), a definition
by a lambda term (`definition.p`, whose proof leaf cites the unfolded
definition), functional extensionality (`funext.p`),
Booleans in term position and Boolean extensionality (`bool_term.p`) and
connectives as terms (`conn_term.p`); two false conjectures that a careless
encoding would prove, which must come out neither Theorem nor a model claim
(`bools_differ.p`: `$o` merged with a one-element `$i`; `lift_free_var.p`: a
lambda term lifted without its free variable); choice and TH1 problems,
including a false type-universal conjecture with a fact at one type; and
two theorems whose witness the problem does not hold
(`comp_k.p`, `comp_leibniz.p`), which give up without the comprehension
constants and are proved with them, while the false conjectures stay
unproved with them too; likewise two theorems whose witness is a Skolem
function or a partial application (`ho_skolem.p`, `partial_app.p`), which
give up without `THVM_ATP_THF_PARTIAL` and are proved with it, and two
false conjectures that the new symbols must not prove (`ho_skolem_false.p`:
the antecedent's Skolem function, with its arguments swapped, is no
witness; `partial_false.p`); two theorems whose witness is an abstraction
of their conclusion (`abs_closure.p`, `abs_induction.p`), with their false
variants (`abs_closure_false.p`, `abs_induction_false.p`); and a lambda
term that is an instance of another (`lam_instance.p`), with a pair that is
one only by capture (`lam_instance_false.p`).

## Results

One core per problem (`THVM_ATP_SCHED_MAX_PAR=1 bin/FindProof --schedule
--proof`), every proof checked by `bin/FindProof --check`. The per-problem
tables are `tools/baselines/thf_baseline30.tsv` and
`tools/baselines/thf_sample300.tsv`. Vampire is the Vampire 5.0.1 release
build as the baseline runs it on every category (`--mode casc`, one core).
That build has no higher-order schedule (its `--schedule` values are the
casc, SAT, LTB, SMT-COMP and induction ones), so these counts compare
FindProof with the general release, not with a higher-order configuration
of Vampire.

| Set | FindProof | Its proofs: VerifiedGood / Unknown / VerifiedBad | Vampire 5.0.1 release (`--mode casc`) | E |
| --- | --- | --- | --- | --- |
| the baseline's 30 THF problems, 120 s | 16 Theorem | 7 / 9 / 0 | 9 Theorem, 1 Satisfiable | 0 |
| 300 TH0 problems drawn at random (fixed seed), 60 s | 146 Theorem | 76 / 70 / 0 | 58 Theorem, 1 ContradictoryAxioms, 1 Satisfiable | not run |

The checker leaves a proof Unknown when it cannot decide a step: the
negation normal form and Skolemization of the large formulas that
unfolding builds (a definition-heavy conjecture becomes one formula with
hundreds of quantifiers) and the equality-encoding steps (`status(esa)`),
which it leaves unconfirmed in FOF proofs too. Before the clausal
superposition lane (`sup`) landed, unfolding the definitions raised the
sample from 97 to 136 (40 gained, 1 lost); `sup` and the refitted schedule
then added 10 (the one lost among them) and lost none.

No problem of the sample that TPTP rates CounterSatisfiable or Satisfiable
(48) came out Theorem, and no problem got a model claim. As a check on the
encoding itself, apart from FindProof's search, Vampire ran for 30 s on the
TF0 encoding of each of those 48 problems: it found 39 satisfiable and
proved none.

On the sample, FindProof and Vampire both prove 48 problems, FindProof
alone 98 and Vampire alone 11: 7 ITP problems of 67 KB to 3.5 MB, 3 small
problems whose encoding Vampire proves, and SEV072^5, whose encoding has a
counter-model, so its proof needs a term the encoding cannot build.

The 106 problems of the sample that are theorems (or unsatisfiable) and
were not proved, by what Vampire does with their TF0 encoding in 30 s:

| Cause | Problems |
| --- | --- |
| search: Vampire proves the encoding, FindProof did not in 60 s | 27 (ITP 9, SEU 6, SEV 5, others 7) |
| higher-order unification: the encoding has a counter-model, so the proof needs a lambda term that neither the problem nor the comprehension constants hold | 15 (SEV 9, LCL 3, NUM, SEU, SYO) |
| hard or large: neither proves it in time | 62 (ITP 17, 13 of them over 100 KB; NUM 14, GRA 9, SEU 7, SEV 4, others 11) |
| refused | 2 (an `$int` type; a beta normal form past the node cap) |

No problem of the sample uses choice. The three TH1 problems in the original
30-case run (DAT133^1, ITP052^2, SEV507^1) were measured before monomorphization.
