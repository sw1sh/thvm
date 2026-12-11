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

## In-process TPTP proof search

`TFindProof["TPTP" -> text, specs, TimeConstraint -> seconds]` calls
`thvm_wl_tptp_solve` in the THVMLink library. It uses the same typed
reader, arithmetic decision and TSTP certificate emitter as FindProof.
If the front end leaves an open problem, the clausal pre-pass and
superposition configurations run in sequence over one clausification.
Each attempt gets a deadline within the call's wall time.

A TFA problem is clausified four times in turn, by three encodings of its
arithmetic (item 5 of [Arithmetic (TFA)](#arithmetic-tfa)):

| Encoding | Attempts, in order (share of the wall) |
| --- | --- |
| all theory axioms (`--tfa-axioms=0`) | `FOF_SUP_VAMP` (30%), `TPTP_TFA_VCASC_LANES` (6%), `sup-unfold` (3%), the pre-pass (3%) |
| order and successor axioms, native sort guards (`--tfa-axioms=1 --tff-guards=2`) | `vamp-pre`, `vamp-lpo`, `vamp-sos`, `vamp-lpo-sac` (10%) |
| no axioms (`--tfa-axioms=2`, Vampire's `tha=off`) | `FOF_SUP_TFA_NOAX` (18%), `sup-noax` (8%), `FOF_SUP_TFA_AX2` (10%) |
| order and successor axioms, native sort guards (`--tfa-axioms=1 --tff-guards=2`) | `FOF_SUP_TFA_NAT` (10%), `FOF_SUP_VAMP` (the rest) |

`TPTP_TFA_VCASC_LANES` (`wl/THVMLink/CSource/thvmlink_tptp.c`) holds two of
Vampire's casc strategies for TFA, without the z3 calls (`sas=z3`) the engine
lacks: alone they prove ITP359_1 and SWW577_2, which no other attempt proves
within 15 s.

The second row is the early slot of the ground arithmetic check (item 6):
the attempts in which it closes its proofs within a few thousand steps,
which the last row reaches only past 10 s.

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
available through LibraryLink and FindProof's `--typed-proof=1` option.
The writer recovers a Skolem function's argument and result sorts across
its uses. The `bind` annotation retains the function application from
the Skolemization step. The tag erasure turns universal sort-tag
fixed-point axioms into reflexive tautologies.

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

The in-process clausal solver can lift a TF0 refutation back to typed
TSTP. It constrains variable and Skolem sorts from the input signature,
interprets each sort tag as the identity on that sort, and emits typed
binders and Skolem witness bindings. The lift simplifies equalities made
reflexive by sort-tag erasure and keeps reflexive disequalities already
present in the clausal trace for equality resolution. It keeps the original
untyped refutation if a sort is ambiguous or inconsistent, or if a proof
contains a symbol it cannot recover. At the command line,
`--typed-proof=1` requests the same reconstruction and includes the
input signature in the proof text. The in-process proof uses the
signature of the given problem and declares the new witnesses.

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
   and the second has two readings.
3. **Normalization.** Every term of an arithmetic sort is put in a
   canonical form, as Vampire's theory normalization and polynomial
   evaluation do: a sum of monomials, each a numeral coefficient times a
   product of atoms (variables and terms whose head is not `$sum`,
   `$uminus` or `$product`), in a fixed order, like monomials collected;
   `$to_rat` and `$to_real` of an integer polynomial distribute over it. An
   equation `s = t` becomes `P = N` and a comparison `s < t` becomes
   `N < P`, where `t - s = P - N` with `P` and `N` the monomials of positive
   and of negative coefficient (when all have one sign, each stays on the
   side it came from), divided by the gcd of the coefficients. One whose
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
     a `gaussian_variable_elimination` step.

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
   theory axioms already assume. A proof cites the step's parent and
   `theory(arithmetic)`, and the proof checker abstains on such a step
   rather than refute it in a pure first-order countermodel.

Proofs cite the axioms and facts as `introduced(theory_axiom, [])`, named
`int_less_transitive`, `rat_value_3`, and so on; a normalized record as
`inference(theory_normalization, [status(thm)], [file(...)])`.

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
integers, positive except on equations. A literal's polynomial, and an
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
as parents. The checker (`--check`) abstains on typed records.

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
sorts, an undeclared sort, one symbol declared with two types, a term of
another sort used as a formula) gives up too, as does an arithmetic symbol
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
`bin/test_atp_tff --erase file.p` prints a problem's translation.
