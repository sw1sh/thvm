# Typed first-order input (TF0, TFA)

`bin/FindProof` reads TPTP's typed first-order form without polymorphism
(TF0: `tff(...)` records with sort declarations and typed binders), with or
without arithmetic (TFA: the sorts `$int`, `$rat` and `$real`, numerals and
the arithmetic symbols), by translating it to untyped first-order form (FOF)
before the FOF front end reads the problem. No later stage sees a sort: the clausifier, the
encodings, the clausal pre-pass and the completion engine run on the
translated problem as on any FOF problem, and the SZS status is the FOF one
(Theorem when the conjecture is proved).

The code is `tools/atp_cli/tff_erase.c`, with the arithmetic in
`tools/atp_cli/tff_arith.c`; the tff reader it uses (type declarations,
typed binders, numerals, the refusals) is the TPTP parser of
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

## Arithmetic (TFA)

The arithmetic sorts are sorts like any other, with three additions, after
Vampire's treatment of arithmetic without a decision procedure (evaluation of
interpreted symbols, and the theory axioms of `Shell/TheoryAxioms.cpp`):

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
   and the second has two readings.
3. **Theory axioms.** A sort that keeps an arithmetic operation after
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

Proofs cite the axioms and facts as `introduced(theory_axiom, [])`, named
`int_less_transitive`, `rat_value_3`, and so on.

**Soundness.** Every axiom and fact holds in the standard model of its sort
(the integers, the rationals, the reals), and evaluation only replaces a
term by its value there (a `$real` numeral is a rational, and so is every
value computed from numerals). A refutation of the translation therefore
refutes the problem in every model that reads the arithmetic symbols in the
standard way. The axioms of the first row make every theory sort infinite
(in `X < Y | Y < X + 1` with `Y = X`, irreflexivity leaves `X < X + 1`, so
`X`, `X + 1`, `X + 1 + 1`, ... are all distinct), so it is monotonic and
needs no tag: by the downward Lowenheim-Skolem theorem a model of the
tagged problem has a countable one, in which the finite monotonic sorts
grow to countably infinite too, and the merge of the domains in the
argument above goes through.

**Incompleteness.** The axioms do not determine the integers or the reals:
no first-order axiom set does for the integers, and this one also omits
induction and the facts about numerals beyond those listed. A model of the
translation is therefore no evidence for a model of the problem, and
FindProof never reports Satisfiable or CounterSatisfiable for a problem that
uses an arithmetic sort: the one-element-model claim of the FOF front end is
refused (`g_cli_tfa`), and a saturated search gives up as on any FOF input.

## What is refused

Anything outside TF0 and TFA gives up (SZS GaveUp, the reason on standard
error), as it did before the translation existed:

| Input | Why |
| --- | --- |
| polymorphism (TF1): `!>`, type variables, type constructors with arguments | needs polymorphic sorts |
| FOOL (first-order logic with Booleans as terms): `$o` arguments or variables, `$ite`, `$let`, a predicate used as a term | Booleans as terms |
| higher order: `thf` records | outside first order |
| distinct objects (`"..."`) in a tff record | not implemented |
| `cnf` records next to `tff` records | the reader numbers their variables differently |

An ill-typed problem (an argument of the wrong sort, an equation between two
sorts, an undeclared sort, one symbol declared with two types) gives up too,
as does an arithmetic symbol with the wrong number of arguments or on a sort
it is not defined on (`$quotient` on `$int`), and a numeral past 64 bits.

## Tests

`bin/test_atp_tff` (`tests/atp/test_atp_tff.c`) checks the translation on
inline problems (which sorts are tagged, the tag axioms, the guards, every
refusal, the arithmetic normal forms, evaluation, axioms and facts) and runs
FindProof on the problems of `tests/atp/data/tff/`: typed theorems over two
sorts that need the tags and the guards, a monotonic problem that stays unit
equality, a single-sort problem (Pelletier 55), the cardinality problem that
must not come out Theorem, and a TF1 problem that must give up; and on those
of `tests/atp/data/tfa/`: arithmetic theorems (ground, existential, over
`$int`, `$rat` and `$real`, through the order and through division), a
false conjecture that must not be proved, and a satisfiable problem that
must not be reported satisfiable. `bin/test_atp_tff --erase file.p` prints
a problem's translation.
