# Typed first-order input (TF0)

`bin/FindProof` reads TPTP's typed first-order form without arithmetic or
polymorphism (TF0: `tff(...)` records with sort declarations and typed
binders) by translating it to untyped first-order form (FOF) before the FOF
front end reads the problem. No later stage sees a sort: the clausifier, the
encodings, the clausal pre-pass and the completion engine run on the
translated problem as on any FOF problem, and the SZS status is the FOF one
(Theorem when the conjecture is proved).

The code is `tools/atp_cli/tff_erase.c`; the tff reader it uses (type
declarations, typed binders, the refusals) is the TPTP parser of
`tools/atp_cli/ifeq10.c`. `tools/atp_cli/main.c` calls it on the
preprocessed text (includes spliced, comments dropped) when the problem
holds a `tff(` record, before the quoted-name and number renames.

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

## Why it is sound and complete

If the typed problem has a model, reading each `tag_s` as the identity gives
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

## What is refused

Anything outside TF0 gives up (SZS GaveUp, the reason on standard error),
as it did before the translation existed:

| Input | Why |
| --- | --- |
| arithmetic (TFA): `$int`, `$rat`, `$real`, numerals, `$sum`, `$less`, ... | needs theory reasoning, the roadmap's third step |
| polymorphism (TF1): `!>`, type variables, type constructors with arguments | needs polymorphic sorts |
| FOOL (first-order logic with Booleans as terms): `$o` arguments or variables, `$ite`, `$let`, a predicate used as a term | Booleans as terms |
| higher order: `thf` records | outside first order |
| distinct objects (`"..."`) in a tff record | not implemented |
| `cnf` records next to `tff` records | the reader numbers their variables differently |

An ill-typed problem (an argument of the wrong sort, an equation between two
sorts, an undeclared sort, one symbol declared with two types) gives up too.

## Tests

`bin/test_atp_tff` (`tests/atp/test_atp_tff.c`) checks the translation on
inline problems (which sorts are tagged, the tag axioms, the guards, every
refusal) and runs FindProof on the problems of `tests/atp/data/tff/`: typed
theorems over two sorts that need the tags and the guards, a monotonic
problem that stays unit equality, a single-sort problem (Pelletier 55), the
cardinality problem that must not come out Theorem, and a TFA and a TF1
problem that must give up.
