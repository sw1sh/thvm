// Typed first-order input (tools/atp_cli/tff_erase.c and tff_fool.c over the
// tff reader in tools/atp_cli/ifeq10.c): which sorts the TF0 to FOF
// translation tags, the tag axioms, the fixed-point guards on binders that
// can be existential, the refusals outside TF0, TFA and TX0, the arithmetic
// evaluation, normal forms and theory axioms, the FOOL translation (the sort
// for $o, formulas, $ite and $let in term position), and FindProof's SZS
// status on the problems of tests/atp/data/tff/, tfa/ and txf/ (direct runs,
// each in a forked child).  The soundness cases: plain erasure proves
// card_counter.p's and card_bool.p's false conjectures, so a Theorem there
// fails the test, no arithmetic problem may come out Theorem when false or
// CounterSatisfiable at all, and not_all_true.p is false.
//
// It links the whole FindProof translation unit; FINDPROOF_LIB renames
// its main.
#define FINDPROOF_LIB 1
#include "../../tools/thvm_atp_cli.c"

#include <unistd.h>

static int g_checks = 0;
static int g_fails  = 0;

static void check(int ok, const char *name, const char *what) {
  g_checks++;
  if (!ok) {
    g_fails++;
    printf("  FAIL %s: %s\n", name, what);
  }
}

// The erased text of a problem, or NULL with the give-up reason in why.
static char *erase(const char *text, char *why, size_t cap) {
  jmp_buf jb;
  why[0] = '\0';
  g_tp_giveup_trap = &jb;
  if (setjmp(jb) != 0) {
    g_tp_giveup_trap = NULL;
    snprintf(why, cap, "%s", g_tp_giveup_trap_why);
    return NULL;
  }
  char *out = tff_erase(strdup(text));
  g_tp_giveup_trap = NULL;
  return out;
}

typedef struct {
  const char *name;
  const char *in;
  const char *has[5];
  const char *lacks[4];
} EraseCase;

#define SORTS_AB "tff(a_type, type, a: $tType). tff(b_type, type, b: $tType). "

static const EraseCase k_erase[] = {
  {"one sort is erased as it is",
   "tff(s_type, type, s: $tType). tff(c_decl, type, c: s)."
   "tff(ax, axiom, ![X: s]: X = c)."
   "tff(goal, conjecture, ![X: s, Y: s]: X = Y).",
   {"fof(ax, axiom, (! [X] : X = c)).\n",
    "fof(goal, conjecture, (! [X,Y] : X = Y)).\n"},
   {"tag_", "type"}},
  {"a one-element sort beside a two-element sort is tagged",
   SORTS_AB "tff(b1_decl, type, b1: b). tff(b2_decl, type, b2: b)."
   "tff(a_one, axiom, ![X: a, Y: a]: X = Y). tff(b_two, axiom, b1 != b2)."
   "tff(collapse, conjecture, b1 = b2).",
   {"fof(a_one, axiom, (! [X,Y] : tag_a(X) = tag_a(Y))).\n",
    "fof(b_two, axiom, b1 != b2).\n",
    "fof(collapse, conjecture, b1 = b2).\n",
    "fof(tag_a_1, axiom, ? [X] : tag_a(X) = X).\n"},
   {"tag_b"}},
  {"a function into a tagged sort gets a tag axiom",
   SORTS_AB "tff(b1_decl, type, b1: b). tff(f_decl, type, f: b > a)."
   "tff(a_one, axiom, ![X: a, Y: a]: X = Y)."
   "tff(goal, conjecture, f(b1) = f(b1)).",
   {"fof(tag_a_1, axiom, ! [X1] : tag_a(f(X1)) = f(X1)).\n"},
   {"? [X] : tag_a(X) = X", "tag_b"}},
  {"binders that can be existential are guarded",
   SORTS_AB "tff(a0_decl, type, a0: a). tff(c_decl, type, c: b)."
   "tff(p_decl, type, p: a > $o)."
   "tff(one, axiom, ![X: a, Y: a]: X = Y). tff(some, axiom, ?[X: a]: p(X))."
   "tff(cb, axiom, c = c)."
   "tff(goal, conjecture, ![Z: a]: (p(Z) => p(a0))).",
   {"fof(one, axiom, (! [X,Y] : tag_a(X) = tag_a(Y))).\n",
    "fof(some, axiom, (? [X] : (tag_a(X) = X & p(X)))).\n",
    "fof(goal, conjecture, (! [Z] : ((tag_a(Z) = Z) => (p(Z) => p(a0))))).\n",
    "fof(tag_a_1, axiom, tag_a(a0) = a0).\n"},
   {"tag_b"}},
  {"negative and existential sides are not naked",
   SORTS_AB "tff(c_decl, type, c: a). tff(d_decl, type, d: b)."
   "tff(p_decl, type, p: a > $o). tff(q_decl, type, q: b > $o)."
   "tff(neq, axiom, ![X: a]: (X != c | p(X)))."
   "tff(ex, axiom, ?[X: a]: X = c). tff(qd, axiom, q(d))."
   "tff(goal, conjecture, ?[X: a, Y: a]: X = Y).",
   {"fof(neq, axiom, (! [X] : (X != c | p(X)))).\n",
    "fof(goal, conjecture, (? [X,Y] : X = Y)).\n"},
   {"tag_"}},
  {"an implication's antecedent turns != positive",
   SORTS_AB "tff(c_decl, type, c: a). tff(d_decl, type, d: b)."
   "tff(p_decl, type, p: a > $o). tff(q_decl, type, q: b > $o)."
   "tff(imp, axiom, ![X: a]: (X != c => p(X))). tff(qd, axiom, q(d)).",
   {"fof(imp, axiom, (! [X] : (tag_a(X) != c => p(X)))).\n",
    "fof(tag_a_1, axiom, tag_a(c) = c).\n"},
   {"tag_b"}},
  {"an equivalence counts both polarities",
   SORTS_AB "tff(c_decl, type, c: a). tff(d_decl, type, d: b)."
   "tff(p_decl, type, p: a > $o). tff(q_decl, type, q: b > $o)."
   "tff(iff, axiom, ![X: a]: (p(X) <=> X = c))."
   "tff(ex, axiom, ?[Y: b]: (q(Y) <=> Y = d)).",
   {"fof(iff, axiom, (! [X] : (p(X) <=> tag_a(X) = c))).\n",
    "fof(ex, axiom, (? [Y] : (q(Y) <=> Y = d))).\n"},
   {"tag_b"}},
  {"the default sort $i and undeclared symbols",
   "tff(s_type, type, s: $tType). tff(h_decl, type, h: s > $i)."
   "tff(c_decl, type, c: s)."
   "tff(ax, axiom, ![X]: X = k). tff(hc, axiom, h(c) = k).",
   {"fof(ax, axiom, (! [X] : tag_i(X) = k)).\n",
    "fof(tag_i_1, axiom, tag_i(k) = k).\n",
    "fof(tag_i_2, axiom, ! [X1] : tag_i(h(X1)) = h(X1)).\n"},
   {"tag_s"}},
  {"the tag name avoids the problem's symbols",
   SORTS_AB "tff(tag_a_decl, type, tag_a: b)."
   "tff(a_one, axiom, ![X: a, Y: a]: X = Y). tff(tb, axiom, tag_a = tag_a).",
   {"fof(a_one, axiom, (! [X,Y] : tag_a_(X) = tag_a_(Y))).\n",
    "fof(tag_a__1, axiom, ? [X] : tag_a_(X) = X).\n"},
   {NULL}},
  {"names keep their quotes, a question becomes a conjecture",
   "tff(s_type, type, s: $tType). tff(q_decl, type, 'Q c': s)."
   "tff(1, axiom, ![X: s]: X = 'Q c'). tff(q, question, ?[X: s]: X = 'Q c').",
   {"fof(1, axiom, (! [X] : X = 'Q c')).\n",
    "fof(q, conjecture, (? [X] : X = 'Q c')).\n"},
   {NULL}},
  {"connectives keep their meaning",
   "tff(p_decl, type, p: $o). tff(q_decl, type, q: $o)."
   "tff(c1, axiom, p <= q). tff(c2, axiom, p <~> q). tff(c3, axiom, p ~| q)."
   "tff(c4, axiom, p ~& q). tff(c5, axiom, ~ $true | $false).",
   {"fof(c1, axiom, (q => p)).\n", "fof(c2, axiom, ~ (p <=> q)).\n",
    "fof(c3, axiom, ~ (p | q)).\n", "fof(c4, axiom, ~ (p & q)).\n",
    "fof(c5, axiom, $false).\n"},
   {NULL}},
  {"$true and $false fold away",
   "tff(p_decl, type, p: $o). tff(q_decl, type, q: $o)."
   "tff(t1, axiom, (p | $false) & ($true => q)). tff(t2, axiom, p | $true)."
   "tff(g, conjecture, $true <=> (q & $true)).",
   {"fof(t1, axiom, (p & q)).\n", "fof(g, conjecture, q).\n"},
   {"t2", "$true"}},
  {"ground arithmetic is evaluated",
   "tff(g, conjecture, $less($product(3,4),$sum(10,3)) & $sum(5.55,-3.05) = 2.5"
   " & $quotient_e(7,-2) = -3 & $remainder_e(-7,-2) = 1 & $to_int(-2.5) = -3).",
   {"fof(g, conjecture, $true).\n"},
   {"int_less", "real_"}},
  {"comparisons and differences take their normal forms",
   "tff(a_decl, type, a: $int). tff(r_decl, type, r: $rat)."
   "tff(c1, axiom, $lesseq(a,3)). tff(c2, axiom, $greater(a,$difference(a,2)))."
   "tff(c3, axiom, $greatereq(r,-13/4)). tff(c4, axiom, $sum(a,$uminus(a)) = 0).",
   {"fof(c1, axiom, ~ (int_less(int_3,a))).\n",
    "fof(c2, axiom, int_less(int_sum(a,int_m2),a)).\n",
    "fof(c3, axiom, ~ (rat_less(r,rat_m13_4))).\n",
    "fof(c4, axiom, int_sum(a,int_neg(a)) = int_0).\n"},
   {NULL}},
  {"a theory sort gets its axioms and numeral facts",
   "tff(a_decl, type, a: $int). tff(c1, axiom, $less(3,a))."
   "tff(g, conjecture, $less(4,$sum(a,1))).",
   {"fof(int_less_irreflexive, axiom, ! [X] : ~ int_less(X,X)).\n",
    "fof(int_less_successor, axiom, ! [X,Y] : (int_less(X,Y) | int_less(Y,int_sum(X,int_1)))).\n",
    "fof(int_discrete, axiom, ! [X,Y] : ~ (int_less(X,Y) & int_less(Y,int_sum(X,int_1)))).\n",
    "int_less(int_3,int_4)).\n",
    "int_sum(int_3,int_1) = int_4).\n"},
   {"int_product", "tag_"}},
  {"a comparison alone brings the whole core",
   "tff(a_decl, type, a: $int). tff(b_decl, type, b: $int). tff(c1, axiom, $less(a,b))."
   "tff(c2, axiom, $lesseq(b,2)).",
   {"fof(int_less_total, axiom, ! [X,Y] : (int_less(X,Y) | int_less(Y,X) | X = Y)).\n",
    "fof(int_sum_commutative, axiom,", "fof(int_less_sum, axiom,",
    "int_less(int_1,int_2)).\n", "int_sum(int_1,int_1) = int_2).\n"},
   {"int_product", "tag_"}},
  {"multiplication and division bring their axioms",
   "tff(x_decl, type, x: $real). tff(n_decl, type, n: $int)."
   "tff(c1, axiom, $quotient(x,2.0) = 1.5). tff(c2, axiom, $remainder_e(n,4) = 1).",
   {"fof(real_quotient_inverse, axiom, ! [X,Y] : (Y != real_0 => real_product(real_quotient(X,Y),Y) = X)).\n",
    "fof(real_distributive, axiom,",
    "fof(int_division_e, axiom, ! [X,Y] : (Y != int_0 => X = int_sum(int_product(Y,int_quotient_e(X,Y)),int_remainder_e(X,Y)))).\n",
    "fof(c1, axiom, real_quotient(x,real_2) = real_3_2).\n"},
   {"rat_"}},
  {"division by zero and a rounding tie stay unevaluated",
   "tff(c1, axiom, $quotient(1.0,0.0) = $round(2.5)).",
   {"fof(c1, axiom, real_quotient(real_1,real_0) = real_round(real_5_2)).\n"},
   {NULL}},
  {"numerals alone keep an arithmetic sort ordinary",
   "tff(p_decl, type, p: $int > $o). tff(c1, axiom, p(3)). tff(g, conjecture, ? [X: $int] : X != 1).",
   {"fof(c1, axiom, p(int_3)).\n", "fof(g, conjecture, (? [X] : X != int_1)).\n"},
   {"int_less", "tag_int"}},
  {"a quoted name spelled with a $ is an ordinary symbol",
   "tff(w_type, type, '$ki_world': $tType)."
   "tff(acc_decl, type, '$ki_acc': ('$ki_world' * '$ki_world') > $o)."
   "tff(refl, axiom, ! [W: '$ki_world'] : '$ki_acc'(W,W)).",
   {"fof(refl, axiom, (! [W] : '$ki_acc'(W,W))).\n"},
   {NULL}},
  {"$distinct expands to disequalities",
   "tff(a_decl, type, a: $i). tff(b_decl, type, b: $i). tff(c_decl, type, c: $i)."
   "tff(d, axiom, $distinct(a,b,c)). tff(e, axiom, $distinct(1,2)).",
   {"fof(d, axiom, (a != b & a != c & b != c)).\n"},
   {"fof(e,"}},
  {"a $o quantifier expands over the two truth values",
   "tff(p_decl, type, p: $o > $o). tff(ax, axiom, ![P: $o]: (p(P) | P)).",
   {"fof(ax, axiom, p(ff)).\n", "fof(bool_distinct, axiom, tt != ff).\n"},
   {"bool_exhaustive", "tag_"}},
  {"a $o quantifier too large to expand keeps variables of sort bool",
   "tff(ax, axiom, ![A: $o, B: $o, C: $o, D: $o, E: $o, F: $o, G: $o, H: $o, I: $o]: (A | ~ I)).",
   {"fof(ax, axiom, (! [A,B,C,D,E,F,G,H,I] : (A = tt | ~ (I = tt)))).\n",
    "fof(bool_distinct, axiom, tt != ff).\n",
    "fof(bool_exhaustive, axiom, (! [X] : (X = tt | X = ff))).\n"},
   {NULL}},
  {"a formula in term position is split out of its atom",
   "tff(p_decl, type, p: $i > $o). tff(f_decl, type, f: $o > $i)."
   "tff(ax, axiom, ![X]: (f(~ p(X)) = g(X) & p(X))).",
   {"fof(ax, axiom, (! [X] : (((~ (p(X)) & f(tt) = g(X)) | (p(X) & f(ff) = g(X))) & p(X)))).\n",
    "fof(bool_distinct, axiom, tt != ff).\n"},
   {"bG", "tag_", "bool_exhaustive", "p(X) = tt"}},
  {"a formula split out of an atom is named unless it is a literal",
   "tff(q_decl, type, q: $i > $o). tff(f_decl, type, f: $o > $i)."
   "tff(ax, axiom, ![X]: f(q(X) & q(a)) = g(X)).",
   {"fof(bG0_def, axiom, (! [X] : (bG0(X) <=> (q(X) & q(a))))).\n",
    "fof(ax, axiom, (! [X] : ((bG0(X) & f(tt) = g(X)) | (~ (bG0(X)) & f(ff) = g(X))))).\n"},
   {"tag_"}},
  {"past three formulas in one atom, the next is a bool term",
   "tff(q_decl, type, q: $i > $o). tff(f_decl, type, f: ($o * $o * $o * $o) > $i)."
   "tff(ax, axiom, ![X]: f(q(a), q(b), q(c), q(X)) = g(X)).",
   {"fof(bG0_def, axiom, (! [X] : ((q(X) => bG0(X) = tt) & (~ (q(X)) => bG0(X) = ff)))).\n",
    "((q(a) & ((q(b) & ((q(c) & f(tt,tt,tt,bG0(X)) = g(X)) | ",
    "(~ (q(c)) & f(ff,ff,ff,bG0(X)) = g(X))))))))).\n"},
   {NULL}},
  {"an equation of formulas is an equivalence",
   "tff(p_decl, type, p: $o). tff(q_decl, type, q: $o). tff(ax, axiom, p = q)."
   "tff(n, axiom, (p & q) != $true).",
   {"fof(ax, axiom, (p <=> q)).\n", "fof(n, axiom, ~ ((p & q))).\n"},
   {"bool", "tt"}},
  {"$ite in formula and in term position",
   "tff(p_decl, type, p: $i > $o). tff(c_decl, type, c: $o)."
   "tff(f1, axiom, ![X]: $ite(c, p(X), p(a))). tff(t1, axiom, ![X]: f(X) = $ite(p(X), a, b)).",
   {"fof(f1, axiom, (! [X] : ((c => p(X)) & (~ (c) => p(a))))).\n",
    "fof(iG0_def, axiom, (! [X] : ((p(X) => iG0(X) = a) & (~ (p(X)) => iG0(X) = b)))).\n",
    "fof(t1, axiom, (! [X] : f(X) = iG0(X))).\n"},
   {NULL}},
  {"$let names its bindings, and a body's binder cannot capture",
   "tff(f_decl, type, f: $i > $i). tff(p_decl, type, p: ($i * $i) > $o)."
   "tff(l1, axiom, ![Y]: $let(f: $i > $i, f(X) := g(X, Y), f(f(Y)) = Y))."
   "tff(l2, axiom, ![Y]: $let(c: $i, c := g(Y, Y), ![Y]: p(c, Y))).",
   {"fof(lG0_def, axiom, (! [Y,X] : lG0(Y,X) = g(X,Y))).\n",
    "fof(l1, axiom, (! [Y] : lG0(Y,lG0(Y,Y)) = Y)).\n",
    "fof(lG1_def, axiom, (! [Y] : lG1(Y) = g(Y,Y))).\n",
    "fof(l2, axiom, (! [Y] : (! [Y_1] : p(lG1(Y),Y_1)))).\n"},
   {NULL}},
  {"a tuple binding and a list of bindings are simultaneous",
   "tff(a_decl, type, a: $i). tff(b_decl, type, b: $i). tff(p_decl, type, p: ($i * $i) > $o)."
   "tff(t, axiom, $let([a: $i, b: $i], [a, b] := [b, a], p(a, b)))."
   "tff(l, axiom, $let([a: $i, b: $i], [a := b, b := a], p(a, b))).",
   {"fof(lG0_def, axiom, lG0 = b).\n", "fof(lG1_def, axiom, lG1 = a).\n",
    "fof(t, axiom, p(lG0,lG1)).\n", "fof(l, axiom, p(lG2,lG3)).\n"},
   {NULL}},
  {"a $o binding is a predicate definition, a branch condition is named",
   "tff(p_decl, type, p: $o). tff(q_decl, type, q: $o)."
   "tff(ax, axiom, $let(c: $o, c := ~ p, c | p)). tff(i, axiom, $ite(p & q, p, q)).",
   {"fof(lG0_def, axiom, (lG0 <=> ~ (p))).\n", "fof(ax, axiom, (lG0 | p)).\n",
    "fof(bG0_def, axiom, (bG0 <=> (p & q))).\n",
    "fof(i, axiom, ((bG0 => p) & (~ (bG0) => q))).\n"},
   {NULL}},
  {"arithmetic under $ite",
   "tff(g, conjecture, ! [X: $int] : ~ $less($ite($less(X, 0), $uminus(X), X), 0)).",
   {"fof(iG0_def, axiom, (! [X] : ((int_less(X,int_0) => iG0(X) = int_neg(X)) & "
    "(~ (int_less(X,int_0)) => iG0(X) = X)))).\n",
    "fof(g, conjecture, (! [X] : ~ (int_less(iG0(X),int_0)))).\n"},
   {NULL}},
};

typedef struct {
  const char *in;
  const char *why;
} RefuseCase;

static const RefuseCase k_refuse[] = {
  {"tff(ax, axiom, ![X]: f(X) = $foo(X)).",
   "$foo: $-symbols other than arithmetic, $ite and $let are outside TF0, TFA and TX0"},
  {"tff(c_decl, type, c: $i). tff(ax, axiom, c = 1).", "an equation between sorts $i and $int"},
  {"tff(ax, axiom, ![X]: f(X) = $sum(X, X)).", "$sum on sort $i, which is not arithmetic"},
  {"tff(ax, axiom, $less(1, 2.0)).", "$less on sorts $int and $real"},
  {"tff(ax, axiom, $quotient(4, 2) = 2).", "$quotient is not defined on $int"},
  {"tff(ax, axiom, $sum(1) = 1).", "$sum takes 2 arguments, not 1"},
  {"tff(ax, axiom, ![X: $int]: $sum(X, 1)).", "$sum is used as a formula"},
  {"tff(ax, axiom, 123456789012345678901234567890 = 1).",
   "numeral 123456789012345678901234567890 does not fit in 64 bits"},
  {"tff(c_decl, type, c: $real_t).", "type $real_t is outside TF0 and TFA"},
  {"tff(list_type, type, list: $tType > $tType).", "a type constructor (TF1) is outside TF0"},
  {"tff(nil_decl, type, nil: !>[A: $tType]: list(A)).", "a polymorphic type (!>): TF1 is outside TF0"},
  {"tff(c_decl, type, c: list(a)).", "type constructor list with arguments: TF1 is outside TF0"},
  {"tff(ax, axiom, !>[A: $tType]: p).", "polymorphic quantification (!>): TF1 is outside TF0"},
  {"tff(ax, axiom, ![A: $tType]: p).", "a type variable: TF1 is outside TF0"},
  {"tff(c_decl, type, c: A).", "type variable A: TF1 is outside TF0"},
  {"tff(p_decl, type, p: $i > $o). tff(ax, axiom, ![X]: f(p(X)) = X).",
   "argument 1 of f has sort bool, declared $i"},
  {"tff(dt_decl, type, dt: [$i, $i]).", "a tuple type is not supported"},
  {"tff(p_decl, type, p: $i > $o). tff(ax, axiom, p([a, b])).", "a tuple outside a $let binding"},
  {"tff(ax, axiom, $let(c: $i, d := a, p(c))).", "$let defines d, which it does not type"},
  {"tff(ax, axiom, $let([c: $i, d: $i], c := a, p(c))).", "$let defines d nowhere"},
  {"tff(ax, axiom, $let(f: $i > $i, f(X) := X, p(f))).", "$let symbol f takes 1 arguments, not 0"},
  {"tff(ax, axiom, $let(f: $i > $i, f := a, p(f(a)))).",
   "$let symbol f takes 1 arguments, its definition 0"},
  {"tff(ax, axiom, $let([a: $i, b: $i], [a, b] := f(c), p(a))).",
   "a tuple binding whose value is not a tuple, $ite or $let"},
  {"tff(ax, axiom, ![X: $i]: X).", "variable X of sort $i is used as a formula"},
  {"tff(ax, axiom, 3).", "the number 3 is used as a formula"},
  {"tff(f_decl, type, f: ($i > $i) > $i).", "a higher-order argument type is outside TF0"},
  {"tff(f_decl, type, f: $i > ($i > $i)).", "a higher-order result type is outside TF0"},
  {"tff(ax, axiom, \"one\" = \"two\").", "distinct object \"one\" is not supported in tff"},
  {"tff(s_type, type, s: $tType). tff(t_type, type, t: $tType). tff(f_decl, type, f: s > s)."
   "tff(c_decl, type, c: t). tff(ax, axiom, f(c) = f(c)).",
   "argument 1 of f has sort t, declared s"},
  {"tff(s_type, type, s: $tType). tff(c_decl, type, c: s). tff(ax, axiom, c = d).",
   "an equation between sorts s and $i"},
  {"tff(c_decl, type, c: nosort).", "c: undeclared sort nosort"},
  {"tff(ax, axiom, ![X: nosort]: p(X)).", "variable X: undeclared sort nosort"},
  {"tff(c1, type, c: $i). tff(s_type, type, s: $tType). tff(c2, type, c: s).",
   "c is declared with two types"},
  {"tff(f_decl, type, f: $i > $i). tff(ax, axiom, ![X]: f(X, X) = X).",
   "f is declared with arity 1 and used with arity 2"},
  {"tff(c_decl, type, c: $i). tff(ax, axiom, c).", "c of sort $i is used as a formula"},
  {"tff(c_decl, type, c: $i). thf(ax, axiom, c = c).", "unsupported record 'thf'"},
  {"tff(c_decl, type, c: $i). cnf(ax, axiom, X = c).", "the problem mixes cnf and fof records"},
  {"tff(ax, logic, p).", "unsupported role 'logic'"},
};

static void test_erase(void) {
  char why[512];
  for (size_t i = 0; i < sizeof k_erase / sizeof k_erase[0]; i++) {
    const EraseCase *c = &k_erase[i];
    char *out = erase(c->in, why, sizeof why);
    if (out == NULL) {
      char what[700];
      snprintf(what, sizeof what, "gave up: %s", why);
      check(0, c->name, what);
      continue;
    }
    for (int j = 0; j < 5 && c->has[j] != NULL; j++) {
      char what[600];
      snprintf(what, sizeof what, "no \"%s\" in:\n%s", c->has[j], out);
      check(strstr(out, c->has[j]) != NULL, c->name, what);
    }
    for (int j = 0; j < 4 && c->lacks[j] != NULL; j++) {
      char what[600];
      snprintf(what, sizeof what, "\"%s\" in:\n%s", c->lacks[j], out);
      check(strstr(out, c->lacks[j]) == NULL, c->name, what);
    }
    free(out);
  }
  for (size_t i = 0; i < sizeof k_refuse / sizeof k_refuse[0]; i++) {
    const RefuseCase *c = &k_refuse[i];
    char *out = erase(c->in, why, sizeof why);
    char what[1200];
    snprintf(what, sizeof what, "want a give-up naming \"%s\", got %s%s", c->why,
             (out != NULL) ? "the text:\n" : "", (out != NULL) ? out : why);
    check(out == NULL && strstr(why, c->why) != NULL, c->in, what);
    free(out);
  }
}

static char g_run_out[16384];

// FindProof's SZS status for path (a direct run in a forked child, with
// the extra flag when there is one, its standard output in g_run_out), or ""
// when it prints none.
static void run_status(const char *path, int wall, int proof, const char *flag, char *status,
                       size_t cap) {
  status[0] = '\0';
  g_run_out[0] = '\0';
  int fd[2];
  if (pipe(fd) != 0) {
    return;
  }
  fflush(stdout);
  fflush(stderr);
  pid_t pid = fork();
  if (pid == 0) {
    close(fd[0]);
    dup2(fd[1], 1);
    int dn = open("/dev/null", O_WRONLY);
    if (dn >= 0) {
      dup2(dn, 2);
    }
    unsetenv("FINDPROOF_SLICE");
    char wallarg[32];
    snprintf(wallarg, sizeof wallarg, "--wall=%d", wall);
    char *argv[6] = {(char *)"FindProof", (char *)"--szs", wallarg};
    int argc = 3;
    if (proof) {
      argv[argc++] = (char *)"--proof";
    }
    if (flag != NULL) {
      argv[argc++] = (char *)flag;
    }
    argv[argc++] = (char *)path;
    int rc = findproof_main(argc, argv);
    fflush(stdout);
    _exit(rc);
  }
  close(fd[1]);
  char *buf = g_run_out;
  size_t n = 0;
  for (;;) {
    char sink[4096];
    ssize_t r = read(fd[0], sink, sizeof sink);
    if (r <= 0) {
      break;
    }
    size_t keep = (size_t)r;
    if (keep > sizeof g_run_out - 1 - n) {
      keep = sizeof g_run_out - 1 - n;
    }
    memcpy(buf + n, sink, keep);
    n += keep;
  }
  buf[n] = '\0';
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
  const char *s = strstr(buf, "SZS status ");
  if (s != NULL) {
    s += strlen("SZS status ");
    size_t l = strcspn(s, " \n");
    snprintf(status, cap, "%.*s", (int)l, s);
  }
}

typedef struct {
  const char *file;   // under tests/atp/data/
  const char *want;   // NULL: neither Theorem nor a model claim; "~Theorem": any other status
  const char *flag;   // an extra FindProof flag, or NULL
} RunCase;

static const RunCase k_runs[] = {
  {"tff/two_sorts_theorem.p", "Theorem", NULL},
  {"tff/card_theorem.p", "Theorem", NULL},
  {"tff/exists_fixed_point.p", "Theorem", NULL},
  {"tff/monotonic_ueq.p", "Theorem", NULL},
  {"tff/list_append.p", "Theorem", NULL},
  {"tff/agatha.p", "Theorem", NULL},
  {"tff/card_counter.p", NULL, NULL},
  {"tff/poly_tf1.p", "GaveUp", NULL},
  {"tfa/arith_int.p", "Theorem", NULL},
  {"tfa/ground.p", "Theorem", NULL},
  {"tfa/exists_sum.p", "Theorem", NULL},
  {"tfa/successor.p", "Theorem", NULL},
  {"tfa/count.p", "Theorem", NULL},
  {"tfa/rat_order.p", "Theorem", NULL},
  {"tfa/below.p", "Theorem", NULL},
  {"tfa/real_quotient.p", "Theorem", NULL},
  {"tfa/goal_only.p", "Theorem", "--equals-goal=1"},
  {"tfa/not_theorem.p", NULL, NULL},
  {"tfa/no_model_claim.p", NULL, NULL},
  {"txf/bool_vars.p", "Theorem", NULL},
  {"txf/pigeon.p", "Theorem", NULL},
  {"txf/pred_arg.p", "Theorem", NULL},
  {"txf/ite_max.p", "Theorem", NULL},
  {"txf/let_shadow.p", "Theorem", NULL},
  {"txf/not_all_true.p", "~Theorem", NULL},
  {"txf/card_bool.p", "~Theorem", NULL},
};

// file is relative to tests/atp/data/.
static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void test_runs(void) {
  for (size_t i = 0; i < sizeof k_runs / sizeof k_runs[0]; i++) {
    const RunCase *c = &k_runs[i];
    char path[1024];
    data_path(c->file, path, sizeof path);
    char status[64];
    run_status(path, 20, 0, c->flag, status, sizeof status);
    printf("  %-26s %s\n", c->file, status[0] != '\0' ? status : "(no status)");
    char what[200];
    if (c->want != NULL && strcmp(c->want, "~Theorem") == 0) {
      snprintf(what, sizeof what, "status %s: want any status but Theorem", status);
      check(status[0] != '\0' && strcmp(status, "Theorem") != 0, c->file, what);
    } else if (c->want != NULL) {
      snprintf(what, sizeof what, "status %s, want %s", status, c->want);
      check(strcmp(status, c->want) == 0, c->file, what);
    } else {
      snprintf(what, sizeof what, "status %s: want neither Theorem nor a model", status);
      check(status[0] != '\0' && strcmp(status, "Theorem") != 0 &&
            strcmp(status, "CounterSatisfiable") != 0 && strcmp(status, "Satisfiable") != 0,
            c->file, what);
    }
  }
}

// A proof of a TF0 problem cites the input's records by their names, and
// the tag axioms as introduced.
static void test_proof_leaves(void) {
  char path[1024];
  data_path("tff/card_theorem.p", path, sizeof path);
  char status[64];
  run_status(path, 20, 1, NULL, status, sizeof status);
  const char *want[] = {"card_theorem.p', constant_map)).", "card_theorem.p', a_one)).",
                        "introduced(definition, [new_symbols(definition, [tag_a])]))."};
  for (int i = 0; i < 3; i++) {
    char what[17000];
    snprintf(what, sizeof what, "no leaf ending \"%s\" (status %s):\n%s", want[i], status,
             g_run_out);
    check(strcmp(status, "Theorem") == 0 && strstr(g_run_out, want[i]) != NULL,
          "card_theorem.p --proof", what);
  }
}

// bin/test_atp_tff --erase problem.p prints the problem's translation (its
// includes spliced) instead of testing.
static int print_erased(const char *path) {
  char *raw = tp_read_file(path, NULL);
  if (raw == NULL) {
    fprintf(stderr, "cannot read %s\n", path);
    return 2;
  }
  char why[512];
  char *out = erase(tp_preprocess(path, raw), why, sizeof why);
  free(raw);
  if (out == NULL) {
    fprintf(stderr, "gave up: %s\n", why);
    return 1;
  }
  fputs(out, stdout);
  free(out);
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 3 && strcmp(argv[1], "--erase") == 0) {
    return print_erased(argv[2]);
  }
  test_erase();
  test_runs();
  test_proof_leaves();
  printf("test_atp_tff: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
