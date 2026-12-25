// Typed first-order input (tools/atp_cli/tff_erase.c, tff_fool.c and
// tff_tf1.c over the tff reader in tools/atp_cli/ifeq10.c): which sorts the
// TF0 to FOF translation tags, the tag axioms, the fixed-point guards on
// binders that can be existential, the refusals outside TF0, TFA, TX0 and
// TF1, the arithmetic evaluation, normal forms and theory axioms, the FOOL
// translation (the sort for $o, formulas, $ite and $let in term position),
// the TF1 translation (types as terms, type arguments kept, the binary tag,
// its axioms and guards), and FindProof's SZS status on the problems of
// tests/atp/data/tff/, tf1/, tfa/ and txf/ (direct runs, each in a forked
// child).  The soundness cases: plain erasure proves card_counter.p's,
// card_bool.p's and tf1/card_list.p's false conjectures, and dropping the
// type arguments proves tf1/phantom.p's, so a Theorem there fails the test;
// the monotonicity erasure saturates on card_counter.p and so answers
// CounterSatisfiable (docs/ATP/saturation.md); no arithmetic or TF1
// problem may come out Theorem when false or CounterSatisfiable at all,
// and not_all_true.p is false.  Last, the arithmetic decision's memo.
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
static char *erase_with_relevance(const char *text, char *why, size_t cap, FofRelevance relevance) {
  jmp_buf jb;
  why[0] = '\0';
  g_tp_giveup_trap = &jb;
  if (setjmp(jb) != 0) {
    g_tp_giveup_trap = NULL;
    snprintf(why, cap, "%s", g_tp_giveup_trap_why);
    return NULL;
  }
  char *out = tff_erase_relevance(strdup(text), relevance);
  g_tp_giveup_trap = NULL;
  return out;
}

static char *erase_with_mepo(const char *text, char *why, size_t cap, u32 limit) {
  return erase_with_relevance(text, why, cap, (FofRelevance){.mepo_limit = limit});
}

static char *erase(const char *text, char *why, size_t cap) {
  return erase_with_mepo(text, why, cap, 0);
}

typedef struct {
  const char *name;
  const char *in;
  const char *has[5];
  const char *lacks[4];
} EraseCase;

#define SORTS_AB "tff(a_type, type, a: $tType). tff(b_type, type, b: $tType). "
#define PQ_INT "tff(p_decl, type, p: $int > $o). tff(q_decl, type, q: $int > $o). "
#define LIST "tff(list_type, type, list: $tType > $tType). "
#define NIL "tff(nil_decl, type, nil: !>[A: $tType]: list(A)). "
#define CONS "tff(cons_decl, type, cons: !>[A: $tType]: (A * list(A)) > list(A)). "

static const EraseCase k_erase[] = {
  {"polymorphic let and if in formula position stay formulas",
   "tff(id_decl,type,id:!>[A:$tType]:A>A)."
   "tff(p_decl,type,p:$int>$o). tff(q_decl,type,q:$int>$o)."
   "tff(ax,axiom,![X:$int]:$let(y:$int,y:=id($int,X),$ite(p(X),p(y),q(y)))).",
   {"(p(X) => p(id(ty_int,X)))", "(~ (p(X)) => q(id(ty_int,X)))"},
   {"tx_value", "tx_true", "tx_bool_exhaustive"}},
  {"polymorphic formula if shares its nested condition",
   "tff(id_decl,type,id:!>[A:$tType]:A>A)."
   "tff(p_decl,type,p:$int>$o). tff(q_decl,type,q:$int>$o)."
   "tff(ax,axiom,![X:$int]:$ite($ite(p(X),p(X),q(X)),p(X),q(X))).",
   {"tx_value0_def", "tx_value0(X) = tx_true0"},
   {"tx_value1"}},
  {"polymorphic arithmetic guards the numeric domains of coercions",
   LIST "tff(id_type,type,id:!>[A:$tType]:A>A)."
   "tff(goal,conjecture,![X:$int]:id($rat,$to_rat(X))=$to_rat(X)).",
   {"tag(ty_rat,int_to_rat(X)) = int_to_rat(X)",
    "int_less_irreflexive, axiom, ! [X] : ((tag(ty_int,X) = X) => (~ int_less(X,X)))"},
   {"tag(ty_int,int_to_rat(X))"}},
  {"a quantifier over a short integer range gives its values",
   PQ_INT "tff(ax, axiom, ![X: $int]: ((~ $less(X,0) & $less(X,2)) => (p(X) => q(X))))."
   "tff(goal, conjecture, ?[X: $int]: ($lesseq(1,X) & $greatereq(2,X) & q(X))).",
   {"(p(int_0) => q(int_0))", "(p(int_1) => q(int_1))", "q(int_1) | q(int_2)"},
   {"int_less", "[X", "q(int_3)"}},
  {"the value of one variable bounds the next",
   "tff(r_decl, type, r: ($int * $int) > $o)."
   "tff(ax, axiom, ![X: $int, Y: $int]: (($less(0,X) & $less(X,3) & $lesseq(0,Y) & $less(Y,X)) => r(X,Y))).",
   {"r(int_1,int_0)", "r(int_2,int_0)", "r(int_2,int_1)"},
   {"int_less", "r(int_1,int_1)", "r(int_0"}},
  {"every connective passes the bounds on",
   PQ_INT "tff(a1, axiom, ![X: $int]: (($less(X,0) | $less(1,X)) <= p(X)))."
   "tff(a2, axiom, ![X: $int]: (($lesseq(0,X) & $less(X,2)) ~& q(X)))."
   "tff(goal, conjecture, ?[X: $int]: ($less(X,4) ~| ($less(5,X) | p(X)))).",
   {"~ (p(int_0)) & ~ (p(int_1))", "~ (q(int_0))", "~ (q(int_1))", "~ (p(int_4)) | ~ (p(int_5))"},
   {"int_less", "int_2", "int_3"}},
  {"an integer constant keeps the quantifier",
   PQ_INT "tff(c_decl, type, c: $int)."
   "tff(ax, axiom, ![X: $int]: ((~ $less(X,0) & $less(X,2)) => p(X))). tff(goal, conjecture, p(c)).",
   {"int_less(X,int_0)"}, {"p(int_0)", "p(int_1)"}},
  {"a long or open range keeps the quantifier",
   PQ_INT "tff(a1, axiom, ![X: $int]: ((~ $less(X,0) & $less(X,65)) => p(X)))."
   "tff(a2, axiom, ![X: $int]: (~ $less(X,0) => q(X))).",
   {"int_less(X,int_65)", "=> q(X)"}, {"p(int_0)", "q(int_0)"}},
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
   {"int_less", "_sum(", "_quotient_e(", "_to_int("}},
  {"comparisons take their normal forms, and identities stay as written",
   "tff(a_decl, type, a: $int). tff(r_decl, type, r: $rat)."
   "tff(c1, axiom, $lesseq(a,3)). tff(c2, axiom, $greater(a,$difference(a,2)))."
   "tff(c3, axiom, $greatereq(r,-13/4)). tff(c4, axiom, $sum(a,$uminus(a)) = 0).",
   {"fof(c1, axiom, ~ (int_less(int_3,a))).\n",
    "fof(c3, axiom, ~ (rat_less(r,rat_m13_4))).\n",
    "fof(c4, axiom, int_sum(a,int_neg(a)) = int_0).\n", "fof(c2, axiom, "},
   {NULL}},
  {"an identity that commutativity and associativity give is dropped",
   "tff(c1, axiom, ! [X: $int, Y: $int] : ($lesseq(0, X) => $sum(X, Y) = $sum(Y, X)))."
   "tff(c2, axiom, ! [X: $int, Y: $int, Z: $int] : "
   "$product($product(X, Y), Z) = $product(Y, $product(Z, X)))."
   "tff(c3, axiom, ! [X: $int, Y: $int] : $product(X, $sum(Y, 1)) = $sum($product(X, Y), X)).",
   {"fof(c3, axiom, (! [X,Y] : int_product(X,int_sum(Y,int_1)) = "
    "int_sum(int_product(X,Y),X))).\n",
    "fof(int_product_commutative, axiom, "},
   {"fof(c1, ", "fof(c2, ", NULL}},
  {"a polynomial identity normalizes to $true, $to_rat distributing",
   "tff(g, conjecture, ! [X: $int, Y: $int] : $product($sum(X,Y),$sum(X,Y)) = "
   "$sum($sum($product(X,X),$product(2,$product(X,Y))),$product(Y,Y)))."
   "tff(h, conjecture, ! [X: $int, Y: $int] : $to_rat($sum(X,Y)) = $sum($to_rat(X),$to_rat(Y))).",
   {"fof(g, conjecture, $true).\n", "fof(h, conjecture, $true).\n"},
   {NULL}},
  {"an equation keeps one monomial per side and its coefficients coprime",
   "tff(f_decl, type, f: $int > $int)."
   "tff(c1, axiom, ! [X: $int] : $sum($product(2,X), 4) = $product(6, f(X)))."
   "tff(c2, axiom, ! [X: $int] : $product(2,X) != 1).",
   {"fof(c1, axiom, (! [X] : int_sum(X,int_2) = int_product(int_3,f(X)))).\n",
    "fof(c2, axiom, (! [X] : int_product(int_2,X) != int_1)).\n"},
   {NULL}},
  {"an equation keeps each monomial on its side, so a definition stays one",
   "tff(f_decl, type, f: $int > $int)."
   "tff(c1, axiom, ! [X: $int] : f(X) = $difference($product(X,X),$product(2,X))).",
   {"fof(c1, axiom, (! [X] : f(X) = "},
   {"int_sum(f(X)"}},
  {"a theory sort gets its axioms and numeral facts",
   "tff(a_decl, type, a: $int). tff(c1, axiom, $less(3,a))."
   "tff(g, conjecture, $less(a,4)).",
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
   "tff(p_decl, type, p: $int > $o). tff(c1, axiom, p(3)). tff(g, conjecture, ? [X: $int] : (p(X) & X != 3)).",
   {"fof(c1, axiom, p(int_3)).\n", "fof(g, conjecture, (? [X] : (p(X) & X != int_3))).\n"},
   {"int_less", "tag_int"}},
  {"a numeral past 64 bits is read",
   "tff(p_decl, type, p: $int > $o). tff(c1, axiom, p(123456789012345678901234567890)).",
   {"fof(c1, axiom, p(int_123456789012345678901234567890)).\n"},
   {NULL}},
  {"a numeral past 64 bits is evaluated",
   "tff(c1, axiom, 123456789012345678901234567890 = 1).",
   {"fof(c1, axiom, $false).\n"},
   {NULL}},
  {"a TF1 numeral past 64 bits is evaluated",
   LIST "tff(ax, axiom, 9223372036854775808 = 0).",
   {"fof(ax, axiom, $false).\n"},
   {NULL}},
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
  {"arithmetic under $ite, decided through the definition",
   "tff(g, conjecture, ! [X: $int] : ~ $less($ite($less(X, 0), $uminus(X), X), 0)).",
   {"fof(iG0_def, axiom, (! [X] : ((int_less(X,int_0) => iG0(X) = int_neg(X)) & "
    "(~ (int_less(X,int_0)) => iG0(X) = X)))).\n",
    "fof(g, conjecture, $true).\n"},
   {NULL}},
  {"a conjecture valid in nonlinear integer arithmetic is decided",
   "tff(g1, conjecture, ! [X: $int] : $lesseq(0, $product(X, X)))."
   "tff(g2, conjecture, ! [X: $int, Y: $int] : (($lesseq(0, X) & $lesseq(1, Y)) => "
   "$lesseq(X, $product(X, Y))))."
   "tff(g3, conjecture, ! [X: $int] : ($less(0, X) => $lesseq(1, X)))."
   "tff(g4, conjecture, ! [X: $int, Y: $int] : ? [Z: $int] : ($lesseq(0, Z) & "
   "$sum($product(X, X), $product(Y, Y)) = $sum(Z, $product(2, $product(X, Y)))))."
   "tff(g5, conjecture, ! [X: $int, Y: $rat] : (($lesseq(0, X) & "
   "$lesseq(0/1, $product($to_rat($sum(X, 1)), Y))) => $lesseq(0/1, Y))).",
   {"fof(g1, conjecture, $true).\n", "fof(g2, conjecture, $true).\n",
    "fof(g3, conjecture, $true).\n", "fof(g4, conjecture, $true).\n",
    "fof(g5, conjecture, $true).\n"},
   {NULL}},
  {"a conjecture arithmetic does not decide stays",
   "tff(g1, conjecture, ! [X: $int, Y: $int] : $lesseq(0, $product(X, Y)))."
   "tff(g2, conjecture, ! [X: $rat] : ($less(0/1, X) => $lesseq(1/1, X)))."
   "tff(g3, conjecture, ! [X: $int] : $less(X, $product(X, X)))."
   "tff(g4, conjecture, ! [X: $int, Y: $int] : ($product(X, Y) = 0 => X = 0)).",
   {"fof(g1, conjecture, (! [", "fof(g2, conjecture, (! [", "fof(g3, conjecture, (! [",
    "fof(g4, conjecture, (! ["},
   {NULL}},
  {"definitions unfold and axioms instantiate on the conjecture's terms",
   "tff(p_decl, type, p: $int > $int). tff(rel_decl, type, rel: ($int * $int) > $o)."
   "tff(inv_decl, type, inv: $rat > $rat)."
   "tff(range, axiom, ! [X: $int] : $lesseq(0, p(X)))."
   "tff(def, axiom, ! [X: $int, Y: $int] : (rel(X, Y) <=> $sum(p(X), Y) = $sum(p(Y), X)))."
   "tff(inv_def, axiom, ! [X: $rat] : (X != 0/1 => $product(X, inv(X)) = 1/1))."
   "tff(g1, conjecture, ! [X: $int, Y: $int] : (rel(X, Y) => rel(Y, X)))."
   "tff(g2, conjecture, ! [X: $int, Y: $int] : ((rel(X, Y) & $less(Y, X)) => $less(0, p(X))))."
   "tff(g3, conjecture, ! [X: $rat] : $product($sum(X, X), inv(2/1)) = X).",
   {"fof(g1, conjecture, $true).\n", "fof(g2, conjecture, $true).\n",
    "fof(g3, conjecture, $true).\n"},
   {NULL}},
  {"TF1: types become terms and type arguments stay",
   LIST NIL CONS "tff(p_decl, type, p: !>[A: $tType]: list(A) > $o)."
   "tff(ax, axiom, ![A: $tType, X: A]: p(A, cons(A, X, nil(A))))."
   "tff(g, conjecture, p($i, cons($i, c, nil($i)))).",
   {"fof(ax, axiom, (! [A,X] : p(A,cons(A,X,nil(A))))).\n",
    "fof(g, conjecture, p(ty_i,cons(ty_i,c,nil(ty_i)))).\n"},
   {"tag"}},
  {"TF1: a type quantifier is a term quantifier",
   "tff(ax, axiom, ![A: $tType]: p).",
   {"fof(ax, axiom, (! [A] : p)).\n"},
   {"tag"}},
  {"TF1: a naked variable is tagged with its type",
   LIST NIL "tff(app_decl, type, app: !>[A: $tType]: (list(A) * list(A)) > list(A))."
   "tff(ax, axiom, ![A: $tType, L: list(A)]: app(A, nil(A), L) = L).",
   {"fof(ax, axiom, (! [A,L] : app(A,nil(A),L) = tag(list(A),L))).\n",
    "axiom, (! [T1] : tag(list(T1),nil(T1)) = nil(T1))).\n",
    "axiom, (! [T1,X1,X2] : tag(list(T1),app(T1,X1,X2)) = app(T1,X1,X2))).\n"},
   {NULL}},
  {"TF1: binders that can be existential are guarded",
   LIST "tff(p_decl, type, p: !>[A: $tType]: list(A) > $o)."
   "tff(one, axiom, ![A: $tType, L: list(A), M: list(A)]: L = M)."
   "tff(ax, axiom, ![A: $tType]: ?[L: list(A)]: p(A, L)).",
   {"fof(one, axiom, (! [A,L,M] : tag(list(A),L) = tag(list(A),M))).\n",
    "fof(ax, axiom, (! [A] : (? [L] : (tag(list(A),L) = L & p(A,L))))).\n",
    "fof(tag_1, axiom, (! [T1] : (? [X] : tag(list(T1),X) = X))).\n"},
   {NULL}},
  {"TF1: a naked variable of a type variable types every function",
   "tff(id_decl, type, id: !>[A: $tType]: A > A). tff(f_decl, type, f: $i > $i)."
   "tff(ax, axiom, ![A: $tType, X: A]: id(A, X) = X). tff(fa, axiom, f(a) = a).",
   {"fof(ax, axiom, (! [A,X] : id(A,X) = tag(A,X))).\n", "fof(fa, axiom, f(a) = a).\n",
    "axiom, (! [T1,X1] : tag(T1,id(T1,X1)) = id(T1,X1))).\n", "axiom, tag(ty_i,a) = a).\n",
    "axiom, (! [X1] : tag(ty_i,f(X1)) = f(X1))).\n"},
   {NULL}},
  {"TF1: a type constructor's name avoids the problem's symbols",
   "tff(t_type, type, t: $tType). tff(c_decl, type, c: !>[A: $tType]: A)."
   "tff(p_decl, type, p: t > $o). tff(ax, axiom, p(c(t)) & t = t).",
   {"fof(ax, axiom, (p(c(t_)) & t = t)).\n"},
   {NULL}},
};

typedef struct {
  const char *in;
  const char *why;
} RefuseCase;

static const RefuseCase k_refuse[] = {
  {"tcf(ax, axiom, ?[X]: p(X)).", "expected a universally quantified clause"},
  {"tcf(ax, axiom, ![X]: (p(X) & q(X))).", "expected a universally quantified clause"},
  {"tcf(ax, axiom, p(X)).", "unbound variable X"},
  {"tff(ax, axiom, ![X]: f(X) = $foo(X)).",
   "$foo: $-symbols other than arithmetic, $ite and $let are outside TF0, TFA and TX0"},
  {"tff(c_decl, type, c: $i). tff(ax, axiom, c = 1).", "an equation between sorts $i and $int"},
  {"tff(ax, axiom, ![X]: f(X) = $sum(X, X)).", "$sum on sort $i, which is not arithmetic"},
  {"tff(ax, axiom, $less(1, 2.0)).", "$less on sorts $int and $real"},
  {"tff(ax, axiom, $quotient(4, 2) = 2).", "$quotient is not defined on $int"},
  {"tff(ax, axiom, $sum(1) = 1).", "$sum takes 2 arguments, not 1"},
  {"tff(ax, axiom, ![X: $int]: $sum(X, 1)).", "$sum is used as a formula"},
  {"tff(ax, axiom, 12345678901234567890123456789012345678901 = 1).",
   "numeral 12345678901234567890123456789012345678901 does not fit in 110 bits"},
  {"tff(c_decl, type, c: $real_t).", "type $real_t is outside TF0 and TFA"},
  {"tff(nil_decl, type, nil: !>[A: $tType]: list(A)).", "nil: undeclared type list"},
  {"tff(c_decl, type, c: list(a)).", "c: undeclared type list"},
  {"tff(ax, axiom, !>[A: $i]: p).", "a !> binder must bind a type variable of kind $tType"},
  {"tff(c_decl, type, c: A).", "unbound type variable A"},
  {"tff(c_decl, type, c: !>[A: $i]: A).", "a type variable of a kind other than $tType is outside TF1"},
  {LIST "tff(c_decl, type, c: list).", "c: type list takes 1 arguments, not 0"},
  {LIST NIL "tff(ax, axiom, nil = nil).", "nil takes 1 type and 0 term arguments, not 0"},
  {LIST NIL CONS "tff(ax, axiom, ![A: $tType, B: $tType, X: A]: cons(B, X, nil(B)) = nil(B)).",
   "argument 2 of cons has type A, not B"},
  {LIST NIL "tff(a_type, type, a: $tType). tff(ax, axiom, nil(a) = nil($i)).",
   "an equation between types list(a) and list($i)"},
  {"tff(p_decl, type, p: $i > $o). tff(ax, axiom, ![A: $tType]: p(A)).",
   "type variable A is used as a term"},
  {LIST NIL "tff(ax, axiom, nil(c) = nil(c)).", "type argument 1 of nil: c is not a type"},
  {"tff(f_decl, type, f: (!>[A: $tType]: A) > $i).", "a polymorphic type inside a type is outside TF1"},
  {"tff(f_decl, type, f: $tType > $i).", "f: a $tType argument outside a type constructor is outside TF1"},
  {LIST NIL "tff(ax, axiom, ![A: $tType]: $ite($true, nil(A), $false) = nil(A)).",
   "$ite branches have types list(A) and $o"},
  {LIST "tff(ax, axiom, $sum(1, 1.0) = 2).", "$sum on sorts $int and $real"},
  {LIST "tff(ax, axiom, 12345678901234567890123456789012345678901 = 0).", "does not fit in 110 bits"},
  {LIST "tff(ax, axiom, $quotient(2, 1) = 2).", "$quotient is not defined on $int"},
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

// --- tff_ranges.c against brute force -----------------------------------------
// Random closed formulas over $int with numerals -3..3 and one predicate. Both
// sides are evaluated with the quantifiers over -7..7: a range taken apart
// ends by numerals, so nothing outside can tell them apart.

typedef struct {
  I10Name *v[3];
  int at[3], n;
} RangeEnv;

static unsigned g_range_seed = 1u;

static int range_pick(int n) {
  g_range_seed = g_range_seed * 1103515245u + 12345u;
  return (int)((g_range_seed >> 16) % (unsigned)n);
}

static I10Term *range_side(const RangeEnv *e, int var) {
  return var ? i10_var_term(e->v[range_pick(e->n)])
             : i10_app(i10_symbol(i10_fmt("\x01%d", range_pick(7) - 3), 0, 0), NULL, 0);
}

static I10Form *range_app(int neg, const char *pred, I10Term *l, I10Term *r) {
  I10Term *a[2] = {l, r};
  return i10_flit(i10_lit(neg, i10_atom(0, i10_app(i10_symbol(pred, 2, 1), a, 2), NULL)));
}

static const char *const k_range_less[4] = {"\x03$less", "\x03$lesseq", "\x03$greater", "\x03$greatereq"};

static I10Form *range_literal(const RangeEnv *e) {
  int      neg = range_pick(2), side = range_pick(3), kind = range_pick(6);
  I10Term *l = range_side(e, kind < 2 || side != 0), *r = range_side(e, kind < 2 || side != 1);
  if (kind == 2) {
    return i10_flit(i10_lit(neg, i10_atom(1, l, r)));
  }
  return range_app(neg, kind < 2 ? "r" : k_range_less[range_pick(4)], l, r);
}

static I10Form *range_formula(RangeEnv *e, int depth) {
  if (e->n == 0 || (depth > 0 && e->n < 3 && range_pick(3) == 0)) {
    int      all = range_pick(2), first = e->n;
    I10Form *bound = NULL;
    for (int k = 1 + range_pick(2); k > 0 && e->n < 3; k--) {
      I10Name *x = i10_new_name("X");
      x->sort = "$int";
      e->v[e->n++] = x;
      for (int low = 0; low < 2; low++) {
        const char *op = k_range_less[2 * low + range_pick(2)];
        I10Form    *b = range_pick(5) == 0 ? range_literal(e)
                                           : range_app(0, op, i10_var_term(x), range_side(e, 0));
        bound = bound == NULL ? b : i10_f2(I10F_AND, 0, bound, b);
      }
    }
    I10VSet  vs = i10_vs_of(e->v + first, e->n - first);
    I10Form *body = range_formula(e, depth - 1);
    e->n = first;
    return i10_fq(all ? I10F_ALL : I10F_EX, vs,
                  all ? i10_f2(I10F_CONN, I10C_IMPLIES, bound, body) : i10_f2(I10F_AND, 0, bound, body));
  }
  if (depth <= 0) {
    return range_literal(e);
  }
  I10Form *k[3] = {range_formula(e, depth - 1), range_formula(e, depth - 1), range_literal(e)};
  switch (range_pick(5)) {
    case 0:
      return i10_f1(I10F_NOT, k[0]);
    case 1:
      return i10_f2(I10F_EQUIV, 0, k[0], k[1]);
    case 2:
      return i10_f2(I10F_CONN, range_pick(5), k[0], k[1]);
    default:
      return i10_flist(range_pick(2) ? I10F_AND : I10F_OR, k, 3);
  }
}

static int range_value(const RangeEnv *e, const I10Term *t) {
  if (t->var == NULL) {
    return atoi(t->fun->name->base + 1);
  }
  int i = e->n - 1;
  while (i > 0 && e->v[i] != t->var) {
    i--;
  }
  return e->at[i];
}

static int range_holds(const RangeEnv *e, const I10Atom *a) {
  int x = range_value(e, a->eq ? a->l : a->l->args[0]);
  int y = range_value(e, a->eq ? a->r : a->l->args[1]);
  if (a->eq) {
    return x == y;
  }
  const char *p = a->l->fun->name->base;
  if (p[0] == 'r') {
    return (int)(((unsigned)(x * 31 + y * 17 + 999) * 2654435761u >> 13) & 1u);
  }
  int op = 0;
  while (strcmp(p, k_range_less[op]) != 0) {
    op++;
  }
  return op == 0 ? x < y : op == 1 ? x <= y : op == 2 ? x > y : x >= y;
}

static int range_true(RangeEnv *e, const I10Form *f);

// The quantifier f from its variable number i on.
static int range_quantifier(RangeEnv *e, const I10Form *f, int i) {
  if (i == f->vs.n) {
    return range_true(e, f->k[0]);
  }
  int all = f->kind == I10F_ALL, at = e->n++, holds = all;
  e->v[at] = f->vs.v[i];
  for (int x = -7; x <= 7 && holds == all; x++) {
    e->at[at] = x;
    holds = range_quantifier(e, f, i + 1);
  }
  e->n = at;
  return holds;
}

static int range_true(RangeEnv *e, const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT:
      return range_holds(e, f->lit->a) != f->lit->neg;
    case I10F_NOT:
      return !range_true(e, f->k[0]);
    case I10F_AND:
    case I10F_OR: {
      int all = f->kind == I10F_AND, holds = all;
      for (int i = 0; i < f->n && holds == all; i++) {
        holds = range_true(e, f->k[i]);
      }
      return holds;
    }
    case I10F_EQUIV:
      return range_true(e, f->k[0]) == range_true(e, f->k[1]);
    case I10F_CONN: {
      int a = range_true(e, f->k[0]), b = range_true(e, f->k[1]);
      switch (f->conn) {
        case I10C_IMPLIES:
          return !a || b;
        case I10C_FOLLOWS:
          return a || !b;
        case I10C_XOR:
          return a != b;
        case I10C_NOR:
          return !a && !b;
        default:
          return !a || !b;
      }
    }
    default:
      return range_quantifier(e, f, 0);
  }
}

static void test_ranges(void) {
  int changed = 0, wrong = 0;
  for (int i = 0; i < 2000; i++) {
    i10_reset();
    RangeEnv e = {{NULL}, {0}, 0};
    I10Form *f = range_formula(&e, 3), *g = tr_ranges(f);
    changed += g != f;
    wrong += range_true(&e, f) != range_true(&e, g);
  }
  i10_reset();
  check(changed > 1000, "integer ranges", "most random formulas have a short range");
  check(wrong == 0, "integer ranges", "a formula and its values differ");
}

static void test_fmb_function(void) {
  const char *input = SORTS_AB
    "tff(d0,type,tag_a:a). tff(d1,type,u:b)."
    "tff(d2,type,f:a>a). tff(d3,type,p:(a*b)>$o)."
    "tff(one,axiom,![X:a]:X=tag_a)."
    "tff(some,axiom,?[Y:a]:p(f(f(Y)),u))."
    "tff(goal,conjecture,![Z:a]:p(Z,u)).";
  char why[512];
  char *before = erase(input, why, sizeof why);
  int projections = 0;
  char *out = tff_erase_mode(strdup(input), (FofRelevance){0}, &projections);
  check(projections == 1 && strstr(out, "tag_a_(X) = tag_a_(tag_a)") &&
        strstr(out, "p(tag_a_(f(tag_a_(f(tag_a_(Y))))),u)") &&
        strstr(out, "p(tag_a_(Z),u)") && !strstr(out, "tag_b"),
        "fmb/function", "fresh projection on each occurrence, including nested results");
  check(!strstr(out, "tag_a_(Y) = Y") && !strstr(out, "tag_a_(Z) = Z") &&
        !strstr(out, "tag_a__1"), "fmb/function", "no fixed-point constraints");
  char *after = erase(input, why, sizeof why);
  check(before && after && !strcmp(before, after) && strstr(after, "tag_a__1") &&
        strstr(after, "tag_a_(Y) = Y"), "fmb/function", "ordinary erasure restored");
  free(before);
  free(out);
  free(after);
}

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
  {"tff/tcf_quantified.p", "Theorem", NULL},
  {"tff/two_sorts_theorem.p", "Theorem", NULL},
  {"tff/card_theorem.p", "Theorem", NULL},
  {"tff/exists_fixed_point.p", "Theorem", NULL},
  {"tff/monotonic_ueq.p", "Theorem", NULL},
  {"tff/list_append.p", "Theorem", NULL},
  {"tff/agatha.p", "Theorem", NULL},
  {"tff/card_counter.p", "CounterSatisfiable", NULL},
  {"tf1/app_nil.p", "Theorem", NULL},
  {"tf1/list_append.p", "Theorem", NULL},
  {"tf1/card_theorem.p", "Theorem", NULL},
  {"tf1/poly_pred.p", "Theorem", NULL},
  {"tf1/card_list.p", NULL, NULL},
  {"tf1/phantom.p", NULL, NULL},
  {"tf1/tx1_formula_arg.p", "Theorem", NULL},
  {"tf1/tx1_bool_instance.p", "Theorem", NULL},
  {"tf1/tx1_let.p", "Theorem", NULL},
  {"tf1/tx1_bool_guard.p", NULL, NULL},
  {"tf1/poly_arith.p", "Theorem", NULL},
  {"tf1/tx1_arith_let.p", "Theorem", NULL},
  {"tf1/poly_arith_guard.p", NULL, NULL},
  {"tfa/arith_int.p", "Theorem", NULL},
  {"tfa/ground.p", "Theorem", NULL},
  {"tfa/exists_sum.p", "Theorem", NULL},
  {"tfa/successor.p", "Theorem", NULL},
  {"tfa/count.p", "Theorem", NULL},
  {"tfa/rat_order.p", "Theorem", NULL},
  {"tfa/below.p", "Theorem", NULL},
  {"tfa/real_quotient.p", "Theorem", NULL},
  {"tfa/decided.p", "Theorem", NULL},
  {"tfa/shifted.p", "Theorem", NULL},
  {"tfa/monotone.p", "Theorem", NULL},
  {"tfa/remainder.p", "Theorem", NULL},
  {"tfa/witness.p", "Theorem", NULL},
  {"tfa/witness_between.p", "Theorem", NULL},
  {"tfa/witness_between_sat.p", "~Theorem", NULL},
  {"tfa/univ_conj.p", "Theorem", NULL},
  {"tfa/univ_conj_sat.p", "~Theorem", NULL},
  {"tfa/PUZ133_2.p", "Theorem", NULL},
  {"tfa/mod_idempotent.p", "Theorem", NULL},
  {"tfa/power_monotone.p", "Theorem", NULL},
  {"tfa/decreasing.p", NULL, NULL},
  {"tfa/goal_only.p", "Theorem", "--equals-goal=1"},
  {"tfa/not_theorem.p", "CounterSatisfiable", NULL},
  {"tfa/no_model_claim.p", "Theorem", NULL},
  {"tfa/two_atom_equation.p", "Theorem", NULL},
  {"tfa/two_atom_equation_sat.p", "~Theorem", NULL},
  {"tfa/degree_eleven.p", "Theorem", NULL},
  {"tfa/degree_eleven_sat.p", "~Theorem", NULL},
  {"tfa/degree_three.p", "Theorem", NULL},
  {"tfa/degree_three_sat.p", "~Theorem", NULL},
  {"tfa/degree_four.p", "Theorem", NULL},
  {"tfa/degree_four_sat.p", "~Theorem", NULL},
  {"tfa/quotient_signs.p", "Theorem", NULL},
  {"tfa/quotient_signs_sat.p", "~Theorem", NULL},
  {"tfa/evaluated.p", "Theorem", NULL},
  {"tfa/finite_sort.p", "~Theorem", NULL},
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
      snprintf(what, sizeof what, "status %s: want neither a refutation nor a model", status);
      check(status[0] != '\0' && strcmp(status, "Theorem") != 0 &&
            strcmp(status, "ContradictoryAxioms") != 0 && strcmp(status, "Unsatisfiable") != 0 &&
            strcmp(status, "CounterSatisfiable") != 0 && strcmp(status, "Satisfiable") != 0,
            c->file, what);
    }
  }
}

// A proof of a TF0 or TF1 problem cites the input's records by their names,
// and the tag axioms as introduced; the proof of a conjecture arithmetic
// decides is the decision's refutation, which cites the conjecture and the
// axioms its instances come from, with each instance's bindings, the clauses
// an axiom Skolemizes into in one record, and the theory lemmas with their
// certificates (shifted.p, a cut), also when only the wide pass (matching
// modulo arithmetic, completing a binding, Skolemizing an axiom) finds the
// instances, or a case needs a three-way sign split, whose trichotomy is a
// clause, and a product (mod_idempotent.p) or a product of two instances
// (power_monotone.p); a lemma the decision refutes by substituting
// equations is certified with them derived: an equation integer bounds give
// by antisymmetry (bound_congruence.p), an equation solved for an atom
// (solved_congruence.p), each printed (equation) and rewritten with
// (congruence).
static void test_proof_leaves(void) {
  static const struct {
    const char *file;
    const char *want[3];
  } k[] = {
    {"tff/tcf_quantified.p",
     {"tcf_quantified.p', step)).", "tcf_quantified.p', seed)).",
      "tcf_quantified.p', goal))."}},
    {"tff/card_theorem.p",
     {"card_theorem.p', constant_map)).", "card_theorem.p', a_one)).",
      "introduced(definition, [new_symbols(definition, [tag_a])]))."}},
    {"tf1/app_nil.p",
     {"app_nil.p', app_nil)).", "app_nil.p', app_nil_nil)).",
      "introduced(definition, [new_symbols(definition, [tag])]))."}},
    {"tfa/decided.p",
     {"decided.p', square_mean)])).", "decided.p', range_p)).",
      "inference(instantiation, [status(thm), bind(X, sk_X)], ["}},
    {"tfa/shifted.p",
     {"shifted.p', g_f_nonnegative)).", "shifted.p', g_f_shift)).",
      "certificate([cut(c1, [h1:1], 1), sum([c1:1, h2:1, h3:1], -1)])"}},
    {"tfa/monotone.p",
     {"monotone.p', f_step)).", "monotone.p', f_increasing)).",
      "inference(instantiation, [status(thm), bind(X, a), bind(Y, $sum(a, 1))], ["}},
    {"tfa/unfolded_trigger.p",
     {"unfolded_trigger.p', closure)).", "d(sk_X, $sum(1, 1))",
      "inference(theory_normalization,"}},
    {"tfa/remainder.p",
     {"remainder.p', rem_of_sum)).", "remainder.p', rem_unique)).",
      "inference(instantiation, [status(thm), bind("}},
    {"tfa/witness.p",
     {"witness.p', nonnegative_image)).", "witness.p', q_on_image)).",
      "inference(skolemize, [status(esa), new_symbols(skolem, [sK0])], ["}},
    {"tfa/mod_idempotent.p",
     {"mod_idempotent.p', division)).", "mod_idempotent.p', md_range)).",
      "introduced(tautology, [trichotomy])"}},
    {"tfa/power_monotone.p",
     {"power_monotone.p', pw_add)).", "power_monotone.p', pw2_positive)).",
      "certificate([cut(c1, [h1:1], 1), product(p1, h2, h4), sum([c1:1, h3:1, p1:1], -1)])"}},
    {"tfa/bound_congruence.p",
     {"bound_congruence.p', p_f_unit)).",
      "certificate([cut(c1, [h2:1], 1), antisymmetry(a1, h1, c1), equation(e1, [a1:1], 1, $fot(sk_X), $fot(0)), ",
      "congruence(g1, e1, h4), complementary(h3, g1)])"}},
    {"tfa/evaluated.p",
     {"evaluated.p', step)).", "p(9), inference(evaluation, [status(thm)], [",
      ", theory(arithmetic)]))."}},
    {"tfa/witness_between.p",
     {"witness_between.p', between)])).",
      "inference(instantiation, [status(thm), bind(X, 3), bind(Y, 101/300)], [",
      "tff(tv3, plain, $false, inference(evaluation, [status(thm)], [tv2]))."}},
    {"tfa/exists_sum.p",
     {"exists_sum.p', exists_sum)",
      "~ ($sum(7, 3) = 10), inference(instantiation, [status(thm), bind(X, 7)], [",
      "inference(evaluation, [status(thm)], [tv2]))."}},
    {"tfa/univ_conj.p",
     {"univ_conj.p', bound)).", "inference(instantiation, [status(thm)], [tv",
      "inference(skolemize, [status(thm)], [tv1])"}},
    {"tfa/solved_congruence.p",
     {"solved_congruence.p', p_f_sum)).", "solved_congruence.p', p_f_value)).",
      "certificate([equation(e1, [h1:1], 1, $fot(sk_X), $fot($sum($uminus(b), 3))), congruence(g1, e1, h2), "
      "complementary(g1, h3)])"}},
  };
  for (size_t c = 0; c < sizeof k / sizeof k[0]; c++) {
    char path[1024];
    data_path(k[c].file, path, sizeof path);
    char status[64];
    run_status(path, 20, 1, NULL, status, sizeof status);
    for (int i = 0; i < 3; i++) {
      char what[17000];
      snprintf(what, sizeof what, "the proof lacks \"%s\" (status %s):\n%s", k[c].want[i], status,
               g_run_out);
      check(strcmp(status, "Theorem") == 0 && strstr(g_run_out, k[c].want[i]) != NULL, k[c].file,
            what);
    }
  }
}

static int memo_lines(const char *path) {
  FILE *fp = fopen(path, "r");
  int n = 0;
  for (int c; fp != NULL && (c = fgetc(fp)) != EOF;) {
    n += (c == '\n');
  }
  if (fp != NULL) {
    fclose(fp);
  }
  return n;
}

// The schedule's memo of undecided conjectures (FINDPROOF_TV_MEMO): a
// conjecture the decision fails on is recorded once, a decided one never,
// and a recorded one is not decided again.
static void test_decision_memo(void) {
  char decided[1024], undecided[1024], why[512];
  data_path("tfa/decided.p", decided, sizeof decided);
  data_path("tfa/decreasing.p", undecided, sizeof undecided);
  char *raw = tp_read_file(decided, NULL);
  char *pre = (raw != NULL) ? tp_preprocess(decided, raw) : NULL;
  free((pre != NULL) ? erase(pre, why, sizeof why) : NULL);
  free(pre);
  free(raw);
  u64 key = tv_memo_key("square_mean");
  char memo[] = "/tmp/thvm_tv_memo_XXXXXX";
  int fd = mkstemp(memo);
  check(fd >= 0, "memo", "mkstemp failed");
  if (fd < 0) {
    return;
  }
  close(fd);
  setenv("FINDPROOF_TV_MEMO", memo, 1);
  char status[64], what[200];
  run_status(decided, 20, 0, NULL, status, sizeof status);
  snprintf(what, sizeof what, "decided.p: status %s, %d memo lines, want Theorem and 0", status,
           memo_lines(memo));
  check(strcmp(status, "Theorem") == 0 && memo_lines(memo) == 0, "memo", what);
  for (int run = 1; run <= 2; run++) {
    run_status(undecided, 3, 0, NULL, status, sizeof status);
    snprintf(what, sizeof what, "decreasing.p run %d: %d memo lines, want 1", run,
             memo_lines(memo));
    check(memo_lines(memo) == 1, "memo", what);
  }
  FILE *fp = fopen(memo, "a");
  if (fp != NULL) {
    fprintf(fp, "%016llx\n", (unsigned long long)key);
    fclose(fp);
  }
  run_status(decided, 5, 1, NULL, status, sizeof status);
  snprintf(what, sizeof what, "decided.p recorded: status %s, want one without the decision",
           status);
  check(status[0] != '\0' && strstr(g_run_out, "arithmetic_decision") == NULL &&
            strstr(g_run_out, "tff(tv0, ") == NULL,
        "memo", what);
  printf("  memo                       %d lines\n", memo_lines(memo));
  unsetenv("FINDPROOF_TV_MEMO");
  unlink(memo);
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

static void test_input_markers(void) {
  const char *comment = "% thf( AXIOMS\ncnf(a,axiom,f(a)=b). % include( fof(\r\n% cnf(";
  check(tp_raw_marker(comment, "cnf(") && !tp_raw_marker(comment, "thf(") &&
        !tp_raw_marker(comment, "AXIOMS") && !tp_raw_marker(comment, "include(") &&
        !tp_raw_marker(comment, "fof("),
        "raw markers", "skip headers and trailing comments, including a final comment");
  check(tp_raw_marker("  % fof( fof(\n%fof(\n  fof(", "fof(") &&
        tp_raw_marker("include(% include(\n", "include(") &&
        !tp_raw_marker("fo\nf(\nfo%f(\n", "fof("),
        "raw markers", "find the first uncommented match without crossing a line");
  check(!thf_has_record("cnf(a,axiom,'thf(' = b).\ncnf(b,axiom,my_thf(a)=a).") &&
        thf_has_record("cnf(a,axiom,'thf(' = b).\nthf("),
        "typed markers", "the higher-order reader still skips quotes and checks word boundaries");
}

static void test_prepared_ueq(void) {
  test_input_markers();
  // Direct erasure allocates outside the per-solve allocator. Even
  // a solve that expires before loading must release that state safely.
  char why[512];
  char *erased = erase("tff(c,type,c:$i). tff(a,axiom,c=c).", why, sizeof why);
  check(erased != NULL && !g_embedded_active && g_fmb_decl != NULL,
        "prepared UEQ", "standalone typed erasure retains its declarations");
  free(erased);
  size_t expired_len = 0;
  char *expired = tptp_solve_text("expired", "", 0.0, (TptpSolveOptions){0}, &expired_len);
  check(expired != NULL && strcmp(expired, "Timeout\n") == 0 &&
        expired_len == strlen(expired) && g_fmb_decl == NULL &&
        !g_embedded_active && !g_embedded_alloc && !g_embedded_bytes,
        "prepared UEQ", "reset standalone state before switching allocators");
  free(expired);

  char main_file[] = "/tmp/findproof-main-XXXXXX";
  char inc_file[] = "/tmp/findproof-include-XXXXXX";
  int fd = mkstemp(main_file);
  int inc = mkstemp(inc_file);
  check(fd >= 0 && inc >= 0, "prepared UEQ", "create main file and include");
  if (fd < 0 || inc < 0) {
    if (fd >= 0) {
      close(fd);
      unlink(main_file);
    }
    if (inc >= 0) {
      close(inc);
      unlink(inc_file);
    }
    return;
  }
  dprintf(inc, "cnf(used,axiom,f('quoted term') = b).\ncnf(other,axiom,a = c).\n");
  close(inc);
  dprintf(fd, "include('%s',[used]).\ncnf(goal,negated_conjecture,f('quoted term') != b).\n",
          strrchr(inc_file, '/') + 1);
  close(fd);
  SchedSource input = {0};
  int order[N_SEQ_MAX];
  double cap[N_SEQ_MAX];
  int steps = sched_sequence(main_file, 5.0, order, cap, &input);
  unlink(inc_file);
  unlink(main_file);
  check(steps == 0 && input.expanded && input.text != NULL && strstr(input.text, "used") != NULL &&
        strstr(input.text, "other") == NULL && strstr(input.text, "include(") == NULL,
        "prepared UEQ", "expand the selected records once");
  check(input.source.has_inc && input.source.nrec == 2u && input.source.in_main != NULL &&
        !input.source.in_main[0] && input.source.in_main[1] && !input.source.pruned &&
        g_tp_rec_in_main == NULL && g_tp_nrec_main == 0u,
        "prepared UEQ", "retain the origin of each selected record");
  TptpSolveOptions options = {.naming_threshold = -1, .emit_saturation = 1u,
                              .expanded_ueq = &input.source};
  size_t len = 0;
  if (input.text != NULL) {
    char *snapshot = strdup(input.text);
    for (int i = 0; i < 2; i++) {
      char *out = tptp_solve_text(main_file, input.text, 3.0, options, &len);
      check(out != NULL && strstr(out, "Unsatisfiable\n") == out &&
            strstr(out, "output end Proof") != NULL && strstr(out, "quoted term") != NULL,
            "prepared UEQ", "replay the same expanded problem without reopening the include");
      free(out);
      check(snapshot != NULL && strcmp(input.text, snapshot) == 0 && input.source.nrec == 2u &&
            input.source.in_main != NULL && !input.source.in_main[0] && input.source.in_main[1],
            "prepared UEQ", "the solver may only rename and free its private copies");
    }
    free(snapshot);
  }
  free(input.text);
  free(input.source.in_main);

  const char *sat = "cnf(goal,negated_conjecture,a != b).\n";
  input = (SchedSource){0};
  g_tptp_ueq_lane = "fmb";
  for (int pruned = 1; pruned >= 0; pruned--) {
    input.source.pruned = pruned;
    char *out = tptp_solve_text("prepared", sat, 2.0, options, &len);
    check(out != NULL && (pruned ? strcmp(out, "GaveUp\n") == 0 :
                          strstr(out, "Satisfiable\n") == out && strstr(out, "output end FiniteModel") != NULL),
          "prepared UEQ", "only the complete input admits a model");
    free(out);
  }
  g_tptp_ueq_lane = NULL;

  char path[512];
  data_path("fof/horn_release_vars.p", path, sizeof path);
  steps = sched_sequence(path, 5.0, order, cap, &input);
  check(steps == 0 && input.text != NULL && !input.expanded && input.source.in_main == NULL,
        "prepared FOF", "ordinary formulas retain the original text");
  free(input.text);
  check(sched_sequence(path, 5.0, order, cap, NULL) > 0,
        "prepared FOF", "the process fallback remains available");
}

static void test_typed_schedule(void) {
  const struct {
    const char *file;
    const char *first_lane;
    int predicate_lane;
  } cases[] = {
    {"tff/monotonic_ueq.p", "fof-avatar", 1},
    {"tfa/arith_int.p", "wm", 0},
    {"thf/choice.p", "wm", 0},
    {"fof/horn_release_vars.p", "wm", 0},
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    char path[512];
    int order[N_SEQ_MAX];
    double cap[N_SEQ_MAX];
    data_path(cases[i].file, path, sizeof path);
    int count = sched_sequence(path, 120.0, order, cap, NULL);
    check(count > 0 && strcmp(SCHEDULE[order[0]].name, cases[i].first_lane) == 0,
          cases[i].file, "one-core schedule starts with the expected lane");
    int pred = sched_lane_ix("sup-pred");
    int has_pred = 0;
    for (int j = 0; j < count; j++) {
      has_pred |= order[j] == pred;
    }
    check(has_pred == cases[i].predicate_lane, cases[i].file,
          "only non-arithmetic TFF schedules the predicate cone");
    if (cases[i].predicate_lane) {
      int tgt = sched_lane_ix("tgt-sel");
      int repeats = 0;
      for (int j = 0; j < count; j++) {
        repeats += order[j] == tgt && cap[j] <= 4.0;
      }
      check(repeats == 2, cases[i].file, "long TFF budget retains the longer retry");
      count = sched_sequence(path, 20.0, order, cap, NULL);
      repeats = 0;
      for (int j = 0; j < count; j++) {
        repeats += order[j] == tgt && cap[j] <= 1.0;
      }
      check(repeats == 1, cases[i].file, "short TFF budget skips an identical retry");
    }
  }
  // TFA input gives the encodings without theory axioms and with native
  // guards their own limits; other input meets those lanes only in the
  // unlimited tail.
  const char *tfa_lanes[] = {"sup-tfa", "sup-tfa-ax2", "sup-tfa-nat", "sup-noax", "sup-tfa-native"};
  const struct {
    const char *file;
    int listed;
  } tfa_cases[] = {{"tfa/arith_int.p", 1}, {"fof/horn_release_vars.p", 0}};
  for (size_t i = 0; i < sizeof tfa_cases / sizeof tfa_cases[0]; i++) {
    char path[512];
    int order[N_SEQ_MAX];
    double cap[N_SEQ_MAX];
    data_path(tfa_cases[i].file, path, sizeof path);
    int count = sched_sequence(path, 120.0, order, cap, NULL);
    for (size_t l = 0; l < sizeof tfa_lanes / sizeof tfa_lanes[0]; l++) {
      int ix = sched_lane_ix(tfa_lanes[l]);
      int listed = 0;
      for (int j = 0; j < count; j++) {
        listed |= order[j] == ix && cap[j] < 1e9;
      }
      check(ix >= 0 && listed == tfa_cases[i].listed, tfa_cases[i].file,
            "only TFA input gives the TFA lanes a limit of their own");
    }
  }
}

static void test_sine_selection(void) {
  const u32 offsets[] = {0, 2, 4, 6, 8, 8};
  const u32 symbols[] = {0, 1, 0, 2, 2, 3, 0, 4};
  const u8 seeds[] = {0, 0, 0, 1, 0};
  const AtpSineInput input = {offsets, symbols, seeds, 5, 5};
  const struct {
    AtpSineOptions options;
    u8 want[5];
  } cases[] = {
    {{1.0f, 1, 0}, {0, 0, 0, 1, 1}},
    {{1.0f, 1, 3}, {1, 1, 0, 1, 1}},
    {{1.0f, 0, 3}, {1, 1, 1, 1, 1}},
    {{3.0f, 1, 0}, {1, 1, 0, 1, 1}},
    {{-1.0f, 1, 0}, {1, 1, 0, 1, 1}},
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    u8 selected[5];
    check(atp_sine_select(&input, cases[i].options, selected, NULL, NULL) &&
          memcmp(selected, cases[i].want, sizeof selected) == 0,
          "SInE", "tolerance, generality and breadth-first depth");
  }
}

// Vampire's SInE levels (justForSineLevels): the seeds and the units
// without symbols 0, a unit reached in round k k + 1, an unreached one 255.
static void test_sine_levels(void) {
  const u32 offsets[] = {0, 2, 4, 6, 8, 8};
  const u32 symbols[] = {0, 1, 0, 2, 2, 3, 0, 4};
  const u8 seeds[] = {0, 0, 0, 1, 0};
  const AtpSineInput input = {offsets, symbols, seeds, 5, 5};
  const struct {
    float tolerance;
    u32 generality;
    u8 want[5];
  } cases[] = {
    {1.0f, 0, {255, 255, 255, 0, 0}},
    {-1.0f, 0, {1, 1, 2, 0, 0}},
    {1.0f, 3, {1, 1, 2, 0, 0}},
    {2.0f, 0, {255, 1, 2, 0, 0}},
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    u8 level[5];
    check(atp_sine_levels(&input, cases[i].tolerance, cases[i].generality, level, NULL, NULL) &&
          memcmp(level, cases[i].want, sizeof level) == 0,
          "SInE", "levels by round, tolerance and generality threshold");
  }
}

static void test_sine_symbol_levels(void) {
  const u32 offsets[] = {0, 2, 4, 6, 8, 8};
  const u32 symbols[] = {0, 1, 0, 2, 2, 3, 0, 4};
  const u8 seeds[] = {0, 0, 0, 1, 0};
  const AtpSineInput input = {offsets, symbols, seeds, 5, 6};
  const struct {
    float tolerance;
    u32 generality;
    u8 bound;
    u8 symbol_levels[6];
  } cases[] = {
    { 1.0f, 0, 2, {1, 0, 0, 0, 1, 0}},
    {-1.0f, 0, 4, {1, 2, 2, 3, 1, 0}},
    { 1.0f, 3, 4, {1, 2, 2, 3, 1, 0}},
    { 2.0f, 0, 4, {1, 0, 2, 3, 1, 0}},
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    u8 level[6];
    u8 bound = 0;
    memset(level, 99, sizeof level);
    check(atp_sine_levels_with_symbols(&input, cases[i].tolerance, cases[i].generality,
                                      NULL, level, &bound, NULL, NULL) &&
          bound == cases[i].bound && memcmp(level, cases[i].symbol_levels, sizeof level) == 0,
          "SInE", "first symbol frontier, unreached symbols and final bound");
  }

  const AtpSineInput empty = {offsets, NULL, NULL, 0, 0};
  u8 bound = 0;
  check(atp_sine_levels_with_symbols(&empty, 1.0f, 0, NULL, NULL, &bound, NULL, NULL) &&
        bound == 2u,
        "SInE", "empty queue still advances the bound at the round marker");
}

static void test_sine_level_saturation(void) {
  enum { units = 258 };
  u32 offsets[units + 1];
  u32 symbols[2 * units - 1];
  u8 seeds[units] = {1};
  u8 unit_levels[units];
  u8 symbol_levels[units + 1];
  u8 bound = 0;
  offsets[0] = 0u;
  offsets[1] = 1u;
  symbols[0] = 0u;
  for (u32 i = 1; i < units; i++) {
    symbols[2u * i - 1u] = i - 1u;
    symbols[2u * i] = i;
    offsets[i + 1u] = 2u * i + 1u;
  }
  const AtpSineInput input = {offsets, symbols, seeds, units, units + 1};
  check(atp_sine_levels_with_symbols(&input, -1.0f, 0, unit_levels, symbol_levels, &bound,
                                    NULL, NULL) &&
        unit_levels[254] == 254u && unit_levels[255] == 255u && unit_levels[257] == 255u &&
        symbol_levels[253] == 254u && symbol_levels[254] == 255u && symbol_levels[257] == 255u &&
        symbol_levels[units] == 0u && bound == 255u,
        "SInE", "raw symbol and unit levels saturate independently of an unseen symbol");
}

static int cancel_mepo(void *context) {
  (void)context;
  return 1;
}

static void test_mepo_selection(void) {
  const u32 offsets[] = {0, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 20, 20};
  const u32 symbols[] = {0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 2, 3};
  const u8 seeds[12] = {1};
  const AtpSineInput input = {offsets, symbols, seeds, 12, 4};
  const u8 narrow[] = {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  const u8 expanded[] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};
  u8 got[12];
  check(atp_mepo_select(&input, 1, got, NULL, NULL) &&
        memcmp(got, narrow, sizeof got) == 0,
        "MePo", "limit excludes mandatory records; equal scores keep input order");
  check(atp_mepo_select(&input, 9, got, NULL, NULL) &&
        memcmp(got, expanded, sizeof got) == 0,
        "MePo", "new symbols extend the next wave, disconnected axioms stay out");
  check(!atp_mepo_select(&input, 9, got, cancel_mepo, NULL),
        "MePo", "ranking honors cancellation");
}

static void test_polymorphic_mepo(void) {
  const char *types =
      "tff(p_type,type,p:!>[A:$tType]:A>$o)."
      "tff(noise_type,type,noise:!>[A:$tType]:A>A).";
  char problem[768];
  char why[512];
  snprintf(problem, sizeof problem, "%s%s", types,
      "tff(unused,axiom,noise($o,$ite(r(a),$true,$false))=$true)."
      "tff(useful,axiom,p($o,$false))."
      "tff(goal,conjecture,p($o,$false)).");
  char *out = erase_with_mepo(problem, why, sizeof why, 1);
  check(out != NULL && strstr(out, "fof(useful,") != NULL &&
        strstr(out, "fof(unused,") == NULL && strstr(out, "noise(") == NULL &&
        strstr(out, "tx_value") == NULL,
        "TF1 MePo", "one original premise and only its generated definitions");
  free(out);

  snprintf(problem, sizeof problem, "%s%s", types,
      "tff(unused,axiom,noise($i,$false)=a)."
      "tff(useful,axiom,p($o,$false))."
      "tff(goal,conjecture,p($o,$false)).");
  out = erase_with_mepo(problem, why, sizeof why, 1);
  check(out == NULL && strstr(why, "argument 2 of noise has type $o") != NULL,
        "TF1 MePo", "unselected original formulas are still type checked");
  free(out);

  snprintf(problem, sizeof problem, "%s%s", types,
      "tff(first,axiom,p($i,a))."
      "tff(second,axiom,~p($i,a)).");
  out = erase_with_mepo(problem, why, sizeof why, 1);
  check(out != NULL && strstr(out, "fof(first,") == NULL &&
        strstr(out, "fof(second,") == NULL,
        "TF1 MePo", "an unseeded problem cannot bypass the input premise limit");
  free(out);
}

static void test_monotyped_mepo(void) {
  const char *types = SORTS_AB
      "tff(c_type,type,c:a). tff(d_type,type,d:b)."
      "tff(f_type,type,f:b>a). tff(unused_type,type,unused:b>a)."
      "tff(p_type,type,p:a>$o). tff(q_type,type,q:b>$o).";
  char problem[768];
  char why[512];
  snprintf(problem, sizeof problem, "%s%s", types,
      "tff(useful,axiom,![X:a]:X=c)."
      "tff(noise,axiom,p($ite(q(d),unused(d),unused(d))))."
      "tff(goal,conjecture,f(d)=c).");
  char *out = erase_with_mepo(problem, why, sizeof why, 1);
  check(out != NULL && strstr(out, "fof(useful,") != NULL &&
        strstr(out, "tag_a(f(X1)) = f(X1)") != NULL &&
        strstr(out, "fof(noise,") == NULL && strstr(out, "unused(") == NULL,
        "TF0 MePo", "one original premise and only its relevant tag axioms");
  free(out);

  snprintf(problem, sizeof problem, "%s%s", types,
      "tff(useful,axiom,![X:a]:X=c)."
      "tff(noise,axiom,p(unused(c)))."
      "tff(goal,conjecture,f(d)=c).");
  out = erase_with_mepo(problem, why, sizeof why, 1);
  check(out == NULL && strstr(why, "argument 1 of unused has sort a, declared b") != NULL,
        "TF0 MePo", "unselected original formulas are still type checked");
  free(out);
}

static void test_monotyped_sine(void) {
  const char *problem = SORTS_AB
      "tff(c_type,type,c:a). tff(d_type,type,d:b)."
      "tff(f_type,type,f:b>a). tff(p_type,type,p:b>$o)."
      "tff(useful,axiom,![X:a]:X=c)."
      "tff(noise,axiom,p(d))."
      "tff(goal,conjecture,f(d)=c).";
  char why[512];
  AtpSineOptions sine = {1.0f, 1u, 0u};
  char *out = erase_with_relevance(problem, why, sizeof why, (FofRelevance){.sine = &sine});
  check(out != NULL && strstr(out, "fof(useful,") != NULL &&
        strstr(out, "tag_a(f(X1)) = f(X1)") != NULL && strstr(out, "fof(noise,") == NULL,
        "TF0 SInE", "select original premises before the sort axioms are introduced");
  free(out);
}

static void test_typed_avatar(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(s_type,type,s:$tType). tff(p_type,type,p:s>$o)."
      "tff(a_type,type,a:s). tff(goal,conjecture,p(a)).", why, sizeof why);
  check(input != NULL && g_prov_lift != NULL, "typed AVATAR", "keep the input signature for the proof");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = "% SZS output start Proof for input\n"
      "fof(sdef0, definition, (spl0 <=> (! [X0] : (p(X0)))), "
      "introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).\n"
      "cnf(p1, plain, (p(X0) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).\n"
      "% SZS output end Proof for input\n";
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "spl0:$o).") != NULL &&
        strstr(lifted, "X0:s") != NULL && strstr(lifted, "[avatar_definition]") != NULL,
        "typed AVATAR", "lift the closed definition and its uses with a Boolean declaration");
  free(lifted);

  const char *unbound = "% SZS output start Proof for input\n"
      "cnf(p1, plain, (p(X0) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).\n"
      "% SZS output end Proof for input\n";
  lifted = tff_proof_lift(unbound);
  check(lifted == NULL, "typed AVATAR", "refuse an undeclared guard");
  free(lifted);
  i10_arena_free();
}

static void test_typed_skolem_function(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(u_type,type,u:$tType). tff(v_type,type,v:$tType)."
      "tff(p_type,type,p:(u*v)>$o). tff(c_type,type,c:u)."
      "tff(ax,axiom, ! [X:u] : ? [Y:v] : p(X,Y)).", why, sizeof why);
  check(input != NULL && g_prov_lift != NULL, "typed Skolem function", "keep the input signature for the proof");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = "% SZS output start Proof for input\n"
      "fof(f0_nnf, plain, ! [X0] : (? [X1] : p(X0,X1)), inference(nnf_transformation, [status(thm)], [f0])).\n"
      "fof(f0_sk, plain, ! [X0] : p(X0,sk0(X0)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f0_nnf])).\n"
      "cnf(c0, plain, p(c,sk0(c)), inference(instantiation, [status(thm)], [f0_sk])).\n"
      "% SZS output end Proof for input\n";
  const char *wrong_arity = "% SZS output start Proof for input\n"
      "fof(f0_nnf, plain, ! [X0] : (? [X1] : p(X0,X1)), inference(nnf_transformation, [status(thm)], [f0])).\n"
      "fof(f0_sk, plain, ! [X0] : p(X0,sk0(X0)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f0_nnf])).\n"
      "cnf(c0, plain, p(c,sk0(c,c)), inference(instantiation, [status(thm)], [f0_sk])).\n"
      "% SZS output end Proof for input\n";
  ProvRec orig[] = {{.sk0 = 0, .skn = 1}};
  ProvRec *saved = g_prov_rec;
  int saved_n = g_prov_nrec;
  u32 saved_skolems = g_fol_skolem_next;
  g_prov_rec = orig;
  g_prov_nrec = 1;
  g_fol_skolem_next = 1;
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "sk0:u>v).") != NULL &&
        strstr(lifted, "bind(X1,sk0(X0))") != NULL,
        "typed Skolem function", "recover the domain and codomain and retain the binding");
  free(lifted);
  lifted = tff_proof_lift(wrong_arity);
  check(lifted == NULL, "typed Skolem function", "reject a symbol used at two arities");
  free(lifted);
  g_prov_rec = saved;
  g_prov_nrec = saved_n;
  g_fol_skolem_next = saved_skolems;
  i10_arena_free();
}

static void test_typed_equality_resolution(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(s_type,type,s:$tType). tff(a_type,type,a:s)."
      "tff(b_type,type,b:s). tff(f_type,type,f:(s*s)>s)."
      "tff(t_type,type,t:$tType). tff(c_type,type,c:t)."
      "tff(q_type,type,q:t>$o). tff(other,axiom,q(c))."
      "tff(comm,axiom, ! [X:s,Y:s] : f(X,Y) = f(Y,X))."
      "tff(singleton,axiom, ! [X:s] : X=a).", why, sizeof why);
  const char *tag = input != NULL ? te_tag_of("s") : NULL;
  check(tag != NULL && g_prov_lift != NULL, "typed equality resolution", "retain the sort tag for lifting");
  if (tag == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = i10_fmt("%% SZS output start Proof for input\n"
      "cnf(c0, axiom, f(X,Y) = f(Y,X), file('input', comm)).\n"
      "cnf(c1, negated_conjecture, f(a,b) != f(b,a), file('input', goal)).\n"
      "cnf(p1, plain, f(a,b) != f(a,b), inference(demodulation, [status(thm)], [c1,c0])).\n"
      "cnf(p2, plain, $false, inference(equality_resolution, [status(thm)], [p1])).\n"
      "cnf(tag_fixed, axiom, %s(a) = a, introduced(definition, [new_symbols(definition, [%s])])).\n"
      "%% SZS output end Proof for input\n", tag, tag);
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "tff(p1, plain, f(a,b) != f(a,b), inference(demodulation") != NULL &&
        strstr(lifted, "tff(p2, plain, $false, inference(equality_resolution") != NULL,
        "typed equality resolution", "retain the disequality premise of equality resolution");
  check(lifted != NULL && strstr(lifted, "tff(tag_fixed, plain, $true,") != NULL,
        "typed equality resolution", "simplify the fixed point introduced by sort-tag erasure");
  free(lifted);
  i10_arena_free();
}

static void test_typed_tfa_clausal(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(p_type,type,primeQ:$int>$o)."
      "tff(d_type,type,divisible:($int*$int)>$o)."
      "tff(g_type,type,gCD:($int*$int)>$int)."
      "tff(ax1,axiom, ! [X0:$int] : ($lesseq(0,X0) => (primeQ(X0) => ! [X1:$int] : ($lesseq(0,X1) => (divisible(X0,X1) => (X1 = 1 | X1 = X0))))))."
      "tff(ax2,axiom, ! [X0:$int,X1:$int] : $lesseq(0,gCD(X0,X1)))."
      "tff(ax3,axiom, ! [X0:$int,X1:$int] : ($lesseq(0,X0) => ($lesseq(0,X1) => divisible(X0,gCD(X0,X1)))))."
      "tff(goal,conjecture, ! [X0:$int,X1:$int] : ($lesseq(0,X0) => ($lesseq(0,X1) => (primeQ(X0) => (gCD(X0,X1) = 1 | gCD(X0,X1) = X0))))).",
      why, sizeof why);
  check(input != NULL && g_cli_tfa && g_prov_lift != NULL,
        "typed TFA clausal", "retain arithmetic erasure maps for clausal proof lifting");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = "% SZS output start Proof for input\n"
      "fof(f0, axiom, (! [X0,X1] : ~ (int_less(gCD(X0,X1),int_0))), file('input', ax2)).\n"
      "fof(f1_nnf, plain, ? [X0] : (~(int_less(X0,int_0)) & primeQ(X0)), inference(nnf_transformation, [status(thm)], [f1])).\n"
      "fof(f1_sk, plain, (~(int_less(sk0,int_0)) & primeQ(sk0)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f1_nnf])).\n"
      "fof(ta0, axiom, ! [X] : ~ (int_less(X,X)), introduced(theory_axiom, [])).\n"
      "cnf(c0, plain, gCD(sk0,X0) = int_1 | int_less(X0,int_0), inference(resolution, [status(thm)], [f0, f1_sk])).\n"
      "% SZS output end Proof for input\n";
  ProvRec orig[] = {{0}, {.sk0 = 0, .skn = 1}};
  ProvRec *saved = g_prov_rec;
  int saved_n = g_prov_nrec;
  u32 saved_skolems = g_fol_skolem_next;
  g_prov_rec = orig;
  g_prov_nrec = 2;
  g_fol_skolem_next = 1;
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "sk0:$int).") != NULL &&
        strstr(lifted, "tff(f0, axiom,") != NULL &&
        strstr(lifted, "$less(gCD(X0,X1),0)") != NULL &&
        strstr(lifted, "gCD(sk0,X0) = 1") != NULL &&
        strstr(lifted, "X0:$int") != NULL &&
        strstr(lifted, "tff(ta0, axiom,") != NULL &&
        strstr(lifted, "int_less") == NULL &&
        strstr(lifted, "int_0") == NULL &&
        strstr(lifted, "int_1") == NULL,
        "typed TFA clausal", "restore $int sorts, $less, numerals, theory axioms and typed Skolems");
  free(lifted);
  g_prov_rec = saved;
  g_prov_nrec = saved_n;
  g_fol_skolem_next = saved_skolems;
  i10_arena_free();
}

static void test_typed_dead_skolem_prune(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(u_type,type,u:$tType). tff(p_type,type,p:u>$o). tff(q_type,type,q:(u*u)>$o)."
      "tff(ax,axiom, ! [X0:u] : (p(X0) <=> ! [X1:u] : q(X0,X1))).", why, sizeof why);
  check(input != NULL && g_prov_lift != NULL, "dead Skolem prune", "keep signature");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = "% SZS output start Proof for input\n"
      "fof(f0, axiom, ! [X0] : (p(X0) <=> ! [X1] : q(X0,X1)), file('input', ax)).\n"
      "fof(f0_nnf, plain, ! [X0] : ((~p(X0) | ! [X1] : q(X0,X1)) & (p(X0) | ? [X1] : ~q(X0,X1))), inference(nnf_transformation, [status(thm)], [f0])).\n"
      "fof(f0_sk, plain, ! [X0,X1] : ((~p(X0) | q(X0,X1)) & (p(X0) | ~q(X0,sk0(X0)))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f0_nnf])).\n"
      "cnf(c0, plain, ~p(X0) | q(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).\n"
      "% SZS output end Proof for input\n";
  ProvRec orig[] = {{.sk0 = 0, .skn = 1}};
  ProvRec *saved = g_prov_rec;
  int saved_n = g_prov_nrec;
  u32 saved_skolems = g_fol_skolem_next;
  g_prov_rec = orig;
  g_prov_nrec = 1;
  g_fol_skolem_next = 1;
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "sk0") == NULL &&
        strstr(lifted, "f0_sk") == NULL && strstr(lifted, "f0_nnf") == NULL &&
        strstr(lifted, "inference(cnf_transformation, [status(thm)], [f0])") != NULL,
        "dead Skolem prune", "drop unused Skolemization and cite source axiom directly");
  free(lifted);
  g_prov_rec = saved;
  g_prov_nrec = saved_n;
  g_fol_skolem_next = saved_skolems;
  i10_arena_free();
}

static void test_typed_ground_avatar_inline(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(s_type,type,s:$tType). tff(p_type,type,p:s>$o). tff(q_type,type,q:s>$o)."
      "tff(a_type,type,a:s). tff(ax1,axiom,p(a)). tff(ax2,axiom,~q(a))."
      "tff(ax3,axiom,~p(a) | q(a)).", why, sizeof why);
  check(input != NULL && g_prov_lift != NULL, "ground AVATAR inline", "keep signature");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);

  const char *trace = "% SZS output start Proof for input\n"
      "fof(f0, axiom, p(a), file('input', ax1)).\n"
      "fof(f1, axiom, ~q(a), file('input', ax2)).\n"
      "fof(f2, axiom, ~p(a) | q(a), file('input', ax3)).\n"
      "fof(sdef0, definition, (spl0 <=> ~p(a)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).\n"
      "fof(sdef1, definition, (spl1 <=> q(a)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).\n"
      "cnf(p1, plain, (~p(a) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).\n"
      "cnf(p2, plain, ~spl0, inference(resolution, [status(thm)], [p1, f0])).\n"
      "cnf(sct0, plain, ~spl0, inference(avatar_contradiction_clause, [status(thm)], [p2])).\n"
      "cnf(p3, plain, (q(a) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).\n"
      "cnf(p4, plain, ~spl1, inference(resolution, [status(thm)], [p3, f1])).\n"
      "cnf(sct1, plain, ~spl1, inference(avatar_contradiction_clause, [status(thm)], [p4])).\n"
      "cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [f2, sdef0, sdef1])).\n"
      "cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, sct0, sct1])).\n"
      "% SZS output end Proof for input\n";
  char *lifted = tff_proof_lift(trace);
  check(lifted != NULL && strstr(lifted, "spl0") == NULL &&
        strstr(lifted, "spl1") == NULL && strstr(lifted, "sdef0") == NULL &&
        strstr(lifted, "proof_guard") == NULL &&
        strstr(lifted, "tff(f1, axiom, ~ (q(a)),") != NULL &&
        strstr(lifted, "tff(p4, plain, ~ (q(a)), inference(resolution, [status(thm)], [f1]))") != NULL &&
        strstr(lifted, "tff(p2, plain, p(a), inference(resolution, [status(thm)], [f0]))") != NULL &&
        strstr(lifted, "inference(avatar_split_clause, [status(thm)], [f2])") != NULL,
        "ground AVATAR inline", "inline ground literal guards and drop tautological components");
  free(lifted);
  i10_arena_free();
}

static void test_typed_resolution_factor(void) {
  char why[512];
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  char *input = erase(
      "tff(s_type,type,s:$tType). tff(a_type,type,a:s)."
      "tff(p_type,type,p:s>$o). tff(q_type,type,q:s>$o). tff(r_type,type,r:s>$o)."
      "tff(ax1,axiom,p(a) | q(a)). tff(ax2,axiom,~p(a) | q(a) | ~r(a)).",
      why, sizeof why);
  check(input != NULL && g_prov_lift != NULL, "resolution factor", "keep signature");
  if (input == NULL || g_prov_lift == NULL) {
    free(input);
    return;
  }
  free(input);
  const char *trace = "% SZS output start Proof for input\n"
      "cnf(c0, axiom, p(a) | q(a), file('input', ax1)).\n"
      "cnf(c1, axiom, ~p(a) | q(a) | ~r(a), file('input', ax2)).\n"
      "cnf(good, plain, q(a) | ~r(a), inference(resolution, [status(thm)], [c0, c1])).\n"
      "cnf(lost, plain, q(a), inference(resolution, [status(thm)], [c0, c1])).\n"
      "cnf(sign, plain, q(a) | r(a), inference(resolution, [status(thm)], [c0, c1])).\n"
      "cnf(full, plain, q(a) | q(a) | ~r(a), inference(resolution, [status(thm)], [c0, c1])).\n"
      "% SZS output end Proof for input\n";
  char *lifted = tff_proof_lift(trace);
  check(lifted && strstr(lifted, "tff(proof_resolvent_2, plain, (q(a) | q(a) | ~ (r(a))), inference(resolution,") &&
        strstr(lifted, "tff(good, plain, (q(a) | ~ (r(a))), inference(factoring, [status(thm)], [proof_resolvent_2])"),
        "resolution factor", "restore signed residuals before removing a duplicate");
  check(lifted && strstr(lifted, "tff(lost, plain, q(a), inference(resolution,") &&
        strstr(lifted, "tff(sign, plain, (q(a) | r(a)), inference(resolution,") &&
        strstr(lifted, "tff(full, plain, (q(a) | (q(a) | ~ (r(a)))), inference(resolution,"),
        "resolution factor", "leave a missing literal, a changed sign and a full resolvent untouched");
  free(lifted);
  i10_arena_free();
}

// Looking up a key a table has can still move the table, and memory released
// afterwards must not hold it.
static void test_release_keeps_tables(void) {
  i10_reset();
  I10StrMap map = {0};
  char *key[32];
  for (int i = 0; i < 32; i++) {
    key[i] = i10_fmt("key%d", i);
    *i10_sm_slot(&map, key[i]) = i + 1;
  }
  I10Mark mark = i10_mark();
  check(*i10_sm_slot(&map, key[7]) == 8 && map.n == 32, "release", "look up in a half full table");
  i10_release(&mark);
  memset(i10_alloc(4096), 'x', 4096);
  int kept = 1;
  for (int i = 0; i < 32; i++) {
    kept &= i10_sm_get(&map, key[i]) == i + 1;
  }
  check(kept, "release", "keep the entries of a table that moved");
  for (int i = 0; i < 200; i++) {
    i10_symbol(i10_fmt("released%d", i), 0, 0);
    I10Mark m = i10_mark();
    I10Fun *f = i10_symbol("released0", 0, 0);
    i10_release(&m);
    memset(i10_alloc(4096), 'x', 4096);
    kept &= i10_symbol("released0", 0, 0) == f;
  }
  check(kept, "release", "keep the symbols of a table that moved");
  i10_arena_free();
}

// A second load of a problem may give the same stand-in to another name.
static void test_renamed_names(void) {
  int on = g_tp_ren_on;
  g_tp_ren_on = 1;
  int held = g_tp_nren;
  tp_ren_note("stand_in_7", 10, "'a name'", 8);
  tp_ren_note("stand_in_7", 10, "'another'", 9);
  check(g_tp_nren == held + 1, "renames", "keep one entry per stand-in");
  TpBuf out = {0};
  const char *text = "p(stand_in_7,stand_in_70,'stand_in_7')";
  tp_unrename_text(&out, text, strlen(text));
  check(out.s != NULL && strcmp(out.s, "p('another',stand_in_70,'stand_in_7')") == 0,
        "renames", out.s);
  free(out.s);
  g_tp_ren_on = on;
}

// Verification conditions join 90000 formulas in one conjunction (SWW756_1).
static void test_long_chain(void) {
  enum { PARTS = 100000 };
  TpBuf in = {0};
  tp_buf_put(&in, "tff(chain,axiom,(", 17);
  for (int i = 0; i < PARTS; i++) {
    char part[24];
    int n = snprintf(part, sizeof part, "%sp%d", i ? " & " : "", i);
    tp_buf_put(&in, part, (size_t)n);
  }
  tp_buf_put(&in, ")). tff(goal,conjecture,p7).", 28);
  char why[256] = "";
  char *out = erase(in.s, why, sizeof why);
  check(out != NULL && strstr(out, "p99999") != NULL, "long chain", why);
  free(out);
  free(in.s);
}

// --- facts that hold in a structure are never refuted ------------------------

static u32 g_facts_seed;

static u32 facts_random(u32 n) {
  g_facts_seed = g_facts_seed * 1664525u + 1013904223u;
  return (g_facts_seed >> 12) % n;
}

typedef struct {
  I10Term *t;
  TaNum    v;
} FactsTerm;

static FactsTerm facts_apply(int op, FactsTerm a, FactsTerm b, int s) {
  TaNum args[] = {a.v, b.v};
  I10Term *kids[] = {a.t, b.t};
  FactsTerm r = {NULL};
  if (ta_eval(op, s, args, &r.v)) {
    int n = k_ta_op[op].arity;
    r.t = i10_app(i10_symbol(i10_fmt("\x03%s", k_ta_op[op].tptp), n, 0), kids, n);
  }
  return r;
}

// A term of sort s, an integer or a real number, with its value.
static FactsTerm facts_term(int s, int depth, const TaNum value[2][3]) {
  static const char *const name[2][3] = {{"fa", "fb", "fc"}, {"fr", "fs", "ft"}};
  static const int whole[] = {TA_SUM, TA_DIFF, TA_PROD, TA_NEG, TA_ABS, TA_QE, TA_QF, TA_QT,
                              TA_RE, TA_RF, TA_RT, TA_TOINT, TA_SUM};
  static const int real[] = {TA_SUM, TA_DIFF, TA_PROD, TA_NEG, TA_ABS, TA_QUOT, TA_FLOOR,
                             TA_CEIL, TA_TRUNC, TA_ROUND, TA_TOREAL, TA_SUM};
  int is_int = s == TA_INT;
  if (depth == 0 || facts_random(4) == 0) {
    FactsTerm r = {NULL};
    if (facts_random(3) == 0) {
      int n = (int)facts_random(7) - 3;
      ta_make(s, n, is_int ? 1 : 1 + facts_random(2), &r.v);
      const char *text = is_int ? i10_fmt("\x01%d", n)
                                : i10_fmt("\x01%s%d.%d", r.v.n < 0 ? "-" : "",
                                          abs((int)(r.v.n / r.v.d)), r.v.n % r.v.d ? 5 : 0);
      r.t = i10_app(i10_symbol(text, 0, 0), NULL, 0);
    } else {
      int k = (int)facts_random(3);
      r.t = i10_app(i10_symbol(name[!is_int][k], 0, 0), NULL, 0);
      r.v = value[!is_int][k];
    }
    return r;
  }
  for (;;) {
    int op = is_int ? whole[facts_random(sizeof whole / sizeof *whole)]
                    : real[facts_random(sizeof real / sizeof *real)];
    int from = op == TA_TOINT ? TA_REAL : op == TA_TOREAL ? TA_INT : s;
    FactsTerm a = facts_term(from, depth - 1, value), b = {NULL};
    if (k_ta_op[op].arity == 2) {
      b = facts_term(from, depth - 1, value);
    }
    FactsTerm r = facts_apply(op, a, b, from);
    if (r.t != NULL) {
      return r;
    }
  }
}

// A literal about two terms, true under the values or the negation of one.
static PcThLit facts_literal(int s, int depth, const TaNum value[2][3], int truth) {
  static const int rel[] = {TA_LESS, TA_LESSEQ, TA_GREATER, TA_GREATEREQ, TA_ISINT};
  FactsTerm a = facts_term(s, depth, value), b = facts_term(s, depth, value);
  int cmp = ta_cmp(&a.v, &b.v), pick = (int)facts_random(8), holds;
  I10Atom *atom;
  if (pick > 4 || (pick == 4 && s == TA_INT)) {
    atom = i10_atom(1, a.t, b.t);
    holds = cmp == 0;
  } else {
    I10Term *kids[] = {a.t, b.t};
    int op = rel[pick], n = k_ta_op[op].arity;
    atom = i10_atom(0, i10_app(i10_symbol(i10_fmt("\x03%s", k_ta_op[op].tptp), n, 1), kids, n), NULL);
    holds = op == TA_ISINT ? a.v.d == 1 : op == TA_LESS ? cmp < 0 : op == TA_LESSEQ ? cmp <= 0 :
            op == TA_GREATER ? cmp > 0 : cmp >= 0;
  }
  return (PcThLit){atom, holds != truth};
}

static void test_arithmetic_facts(int first, int sets) {
  static const char *const name[2][3] = {{"fa", "fb", "fc"}, {"fr", "fs", "ft"}};
  i10_reset();
  pc_tff_fof_reset_erasure();
  if (setjmp(g_i10_jb) != 0) {
    check(0, "arithmetic facts", g_i10_msg);
    return;
  }
  for (int i = 0; i < 6; i++) {
    TeSym *sym = i10_alloc(sizeof *sym);
    *sym = (TeSym){.name = name[i / 3][i % 3], .res = k_ta_sort[i < 3 ? TA_INT : TA_REAL]};
    te_sym_put(sym);
  }
  int wrong = 0, refuted = 0;
  for (int i = first; i < first + sets; i++) {
    g_facts_seed = (u32)i * 7919u + 17u;
    I10Mark mark = i10_mark();
    TaNum value[2][3];
    for (int k = 0; k < 3; k++) {
      ta_make(TA_INT, (int)facts_random(11) - 5, 1, &value[0][k]);
      ta_make(TA_REAL, (int)facts_random(21) - 10, 1 + facts_random(3), &value[1][k]);
    }
    PcThLit lits[8];
    int n = 1 + (int)facts_random(6), depth = 1 + (int)facts_random(3);
    for (int k = 0; k < n; k++) {
      lits[k] = facts_literal(facts_random(3) ? TA_INT : TA_REAL, depth, value, 1);
    }
    int found = pc_th_unsat(lits, n, i % 16 == 0);
    if (found && !wrong++) {
      fprintf(stderr, "arithmetic facts: set %d is refuted\n", i);
    }
    lits[n] = lits[facts_random((u32)n)];
    lits[n].neg ^= 1;
    refuted += pc_th_unsat(lits, n + 1, 0);
    i10_release(&mark);
  }
  check(wrong == 0, "arithmetic facts", "keep every set that holds in a structure");
  check(refuted > sets * 9 / 10, "arithmetic facts", "refute a literal beside its negation");
  i10_arena_free();
}

static void test_symbol_rollback(void) {
  // All five names start at the last slot of the reader's probe table.
  pc_sym_reset();
  u32 a = pc_intern("s68760");
  u32 b = fof_vpp_fresh(NULL, "s109274", 0u, 0u);
  u32 c = fof_vpp_fresh(NULL, "s186433", 0u, 0u);
  u32 d = pc_intern("s593273");
  check(a == PC_LAB_BASE && b == a + 1u && c == b + 1u && d == c + 1u &&
        pc_lookup("s593273") == d && pc_intern("s109274") == b,
        "symbol rollback", "probe cluster wraps with no duplicate");
  pc_sym_truncate(2);
  check(pc_lookup("s68760") == a && pc_lookup("s109274") == b && pc_vpp_introduced(b) &&
        pc_lookup("s186433") == PC_NOT_FOUND && pc_lookup("s593273") == PC_NOT_FOUND,
        "symbol rollback", "retain the original prefix and its introduction marks");
  check(pc_intern("s986301") == c && !pc_vpp_introduced(c) && pc_intern("s186433") == d &&
        pc_lookup("s109274") == b && pc_lookup("s186433") == d,
        "symbol rollback", "replacement labels and new probes after truncation");
  pc_sym_truncate(1);
  check(pc_intern("s593273") == b && !pc_vpp_introduced(b) && pc_lookup("s109274") == PC_NOT_FOUND,
        "symbol rollback", "a second rollback releases reused slots");
  pc_sym_reset();
  check(pc_lookup("s68760") == PC_NOT_FOUND && pc_lookup("s593273") == PC_NOT_FOUND &&
        pc_intern("s109274") == a && !pc_vpp_introduced(a),
        "symbol rollback", "empty probe table after a fresh load");
  pc_sym_reset();
}

// The order of the symbols that a lane under Vampire's input order reads.
static void check_symbol_order(const char *text, const char *want) {
  char got[400] = "", why[512];
  int  mode = g_tfa_axiom_mode;
  g_tfa_axiom_mode = TFA_AS_WRITTEN;
  char *out = erase(text, why, sizeof why);
  g_tfa_axiom_mode = mode;
  for (int i = 0; out != NULL && i < g_te_norder; i++) {
    strncat(got, i > 0 ? " " : "", sizeof got - strlen(got) - 1u);
    strncat(got, g_te_order[i].name, sizeof got - strlen(got) - 1u);
  }
  free(out);
  check(strcmp(got, want) == 0, "symbol order", got);
}

static void test_symbol_order(void) {
  check_symbol_order("tff(a, type, a: $int). tff(p, type, p: $int > $o)."
                     "tff(one, axiom, p($sum(a,3))). tff(b, type, b: $int)."
                     "tff(two, axiom, $less(b,2)). tff(c, type, c: $int). tff(three, axiom, p(c)).",
                     "a p int_3 int_sum b int_2 int_less c");
  // $less, $sum and $uminus stand for $lesseq and $difference, which the
  // text holds; the declaration that nothing uses keeps its place.
  check_symbol_order("tff(a, type, a: $int). tff(p, type, p: $int > $o)."
                     "tff(one, axiom, $lesseq(a,$difference(a,2))). tff(d, type, d: $int)."
                     "tff(c, type, c: $int). tff(two, axiom, p(c)).",
                     "a p int_2 d c int_sum int_neg int_less");
  check_symbol_order("tff(s, type, s: $tType). tff(b, type, b: s). tff(q, type, q: s > $o)."
                     "tff(one, axiom, (q(b) & r)). tff(a, type, a: s). tff(two, axiom, q(a)).",
                     "b q r a");
}

static void test_intro_precedence(void) {
  pc_sym_reset();
  u32 user = pc_intern("sF0");
  u32 fresh = fof_vpp_fresh(NULL, "sF1", 0u, 0u);
  u32 old_ts = FOL_LAB_TSEITIN_BASE, old_sk = FOL_LAB_SKOLEM_BASE;
  u32 old_count = g_fol_skolem_next;
  check(fol_set_label_floor(0x11000u), "introduced symbols", "move reserved ranges");
  g_fol_skolem_next = 2u;
  u32 naming = FOL_LAB_TSEITIN_BASE, sk = FOL_LAB_SKOLEM_BASE, tgt = sk + 1u;
  u32 size = tgt + 1u;
  u32 *ranks = malloc(size * sizeof(u32));
  check(ranks != NULL, "introduced symbols", "allocate ranks");
  if (ranks != NULL) {
    fof_symbol_precedence(NULL, NULL, 0, NULL, FOF_SP_ARITY, FOF_SPB_INTRO, ranks, size);
    check(ranks[old_ts] < ranks[fresh] && ranks[user] < ranks[fresh] &&
          ranks[naming] < ranks[sk] && ranks[sk] < ranks[tgt] && ranks[tgt] < ranks[fresh],
          "intro boost", "only fresh labels cross the extended user range, by age");
    fof_symbol_precedence(NULL, NULL, 0, NULL, FOF_SP_ARITY, FOF_SPB_NON_INTRO, ranks, size);
    check(ranks[tgt] < ranks[user] && ranks[naming] < ranks[old_ts] && ranks[fresh] < ranks[user],
          "non-intro boost", "input labels outrank generated functions and predicates");
    for (u32 i = 0u; i < size; i++) {
      ranks[i] = i;
    }
    Term       used[] = {term_new_ctr(user, NULL, 0u), term_new_ctr(fresh, NULL, 0u),
                         term_new_ctr(sk, NULL, 0u), term_new_ctr(tgt, NULL, 0u)};
    FolClause *unit = fol_clause_new(1u);
    unit->lits[0] = (FolLit){.atom = term_new_ctr(naming, used, 4u)};
    fof_symbol_precedence(&unit, NULL, 1, NULL, FOF_SP_OCCURRENCE, FOF_SPB_NON_INTRO, ranks, size);
    check(ranks[user] < ranks[naming] && ranks[naming] < ranks[sk] && ranks[sk] < ranks[tgt] &&
          ranks[tgt] < ranks[fresh],
          "occurrence", "no boost, and preprocessing names its symbols last");
    fof_symbol_precedence(&unit, NULL, 1, NULL, FOF_SP_FREQUENCY, FOF_SPB_NONE, ranks, size);
    check(ranks[user] < ranks[sk] && ranks[sk] < ranks[tgt] && ranks[tgt] < ranks[fresh],
          "frequency", "symbols of one frequency by age");
    fol_clause_free(unit);
    free(ranks);
  }
  g_fol_lab_tseitin = old_ts;
  g_fol_lab_skolem = old_sk;
  g_fol_skolem_next = old_count;
  pc_sym_reset();
}

// Vampire's signature remembers the input: its goal symbols stay goal symbols
// after the goal is rewritten, and a removed symbol keeps its rank.
static void test_input_precedence(void) {
  enum { EQ = 0u, A1 = 1u, B1 = 2u, MUL = 3u, INV = 4u, S0 = 5u, S1 = 6u, S2 = 7u, S3 = 8u,
         GONE = 9u, LABELS = 10u };
  Term x = term_new_fvr(0u);
  Term a1 = term_new_ctr(A1, NULL, 0u), b1 = term_new_ctr(B1, NULL, 0u);
  Term s0 = term_new_ctr(S0, NULL, 0u), s1 = term_new_ctr(S1, NULL, 0u);
  Term s2 = term_new_ctr(S2, NULL, 0u), s3 = term_new_ctr(S3, NULL, 0u);
  Term inv_a = term_new_ctr(INV, (Term[]){a1}, 1u), inv_b = term_new_ctr(INV, (Term[]){b1}, 1u);
  Term sides[][2] = {
    {term_new_ctr(GONE, (Term[]){x, x}, 2u), x},
    {term_new_ctr(MUL, (Term[]){inv_a, a1}, 2u), term_new_ctr(MUL, (Term[]){inv_b, b1}, 2u)},
    {inv_a, s0},
    {term_new_ctr(MUL, (Term[]){s0, a1}, 2u), s1},
    {inv_b, s2},
    {term_new_ctr(MUL, (Term[]){s2, b1}, 2u), s3},
    {s1, s3},
  };
  FolClause *all[7];
  for (u32 i = 0; i < 7u; i++) {
    all[i] = fol_clause_new(1u);
    all[i]->lits[0].atom = term_new_ctr(EQ, sides[i], 2u);
  }
  u8       input_goals[] = {0u, 1u};
  u8       final_goals[] = {0u, 0u, 0u, 0u, 1u};
  FofInput input = { all, input_goals, 2 };
  u32      ranks[LABELS], weights[LABELS];
  fof_symbol_precedence(all + 2, final_goals, 5, NULL, FOF_SP_UNARY_FIRST, FOF_SPB_GOAL_THEN_UNITS,
                        ranks, LABELS);
  check(ranks[S1] > ranks[INV] && ranks[S3] > ranks[MUL], "precedence without input",
        "only the rewritten goal's symbols are goal symbols");
  fof_symbol_precedence(all + 2, final_goals, 5, &input, FOF_SP_UNARY_FIRST,
                        FOF_SPB_GOAL_THEN_UNITS, ranks, LABELS);
  check(ranks[S0] < ranks[S2] && ranks[S2] < ranks[GONE] && ranks[GONE] < ranks[A1] &&
        ranks[A1] < ranks[B1] && ranks[B1] < ranks[S1] && ranks[S1] < ranks[S3] &&
        ranks[S3] < ranks[MUL] && ranks[MUL] < ranks[INV],
        "precedence with input", "input goal symbols stay above the definitions' own");
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(all + 2, 5, &input, 1u, 0u, FOF_KWS_PRECEDENCE, ranks, weights, LABELS);
  check(weights[GONE] == weights[S2] + 1u && weights[A1] == weights[GONE] + 1u &&
        weights[INV] == weights[S0] + 8u,
        "kws precedence with input", "a removed symbol keeps its rank");
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(all + 2, 5, NULL, 0u, 0u, FOF_KWS_PRECEDENCE, ranks, weights, LABELS);
  u32 top = 0u;
  for (u32 i = 0; i < LABELS; i++) {
    if (weights[i] > top) {
      top = weights[i];
    }
  }
  check(top == 9u && weights[EQ] != 0u && weights[GONE] == 0u, "kws precedence over a part",
        "functions and the predicate share one rank");
  for (u32 i = 0; i < 7u; i++) {
    fol_clause_free(all[i]);
  }
}

static void test_precedence_runs(void) {
  enum { N = 131 };
  u32 freq[N] = {0}, rank[N];
  u8 tier[N] = {0};
  const u32 labels[] = {0, 0, 1, 1, 3, 63, 64, 65, 65, 87, 128, 130, 130};
  FolClause *a = fol_clause_new(9u);
  FolClause *g = fol_clause_new(4u);
  FolClause *cls[] = {a, g};
  u8 goals[] = {0, 1};
  for (u32 j = 0u; j < 13u; j++) {
    u32 lab = labels[j];
    freq[lab]++;
    tier[lab] = j >= 9u;
    cls[j >= 9u]->lits[j >= 9u ? j - 9u : j].atom = term_new_ctr(lab, NULL, 0u);
  }
  for (int mode = FOF_SP_OCCURRENCE; mode <= FOF_SP_REVERSE_FREQUENCY; mode++) {
    for (u32 i = 0u; i < N; i++) {
      rank[i] = i;
    }
    fof_symbol_precedence(cls, goals, 2, NULL, mode, FOF_SPB_GOAL, rank, N);
    int exact = 1;
    for (u32 i = 0u; i < N; i++) {
      u32 before = 0u;
      for (u32 j = 0u; j < N; j++) {
        if (tier[i] != tier[j]) {
          before += tier[j] < tier[i];
        } else if (mode == FOF_SP_OCCURRENCE || freq[i] == freq[j]) {
          before += j < i;
        } else {
          before += mode == FOF_SP_FREQUENCY ? freq[j] > freq[i] : freq[j] < freq[i];
        }
      }
      exact &= rank[i] == before;
    }
    check(exact, "precedence runs", "rank every label across gaps and adjacent ties");
    u32 shuffled[N], again[N];
    memcpy(shuffled, rank, sizeof rank);
    memcpy(again, rank, sizeof rank);
    fof_symbol_precedence_seeded(cls, goals, 2, NULL, mode, FOF_SPB_GOAL, shuffled, N, 71u);
    fof_symbol_precedence_seeded(cls, goals, 2, NULL, mode, FOF_SPB_GOAL, again, N, 71u);
    check(memcmp(shuffled, again, sizeof rank) == 0 && memcmp(shuffled, rank, sizeof rank) != 0,
          "precedence shuffle", "different, repeatable order");
    int legal = 1;
    for (u32 i = 0u; i < N; i++) {
      legal &= shuffled[i] < N && (freq[i] || shuffled[i] == rank[i]);
      for (u32 j = 0u; j < N; j++) {
        legal &= i == j || shuffled[i] != shuffled[j];
        if (tier[i] != tier[j] || (mode != FOF_SP_OCCURRENCE && freq[i] != freq[j])) {
          legal &= (rank[i] < rank[j]) == (shuffled[i] < shuffled[j]);
        }
      }
    }
    check(legal, "precedence shuffle", "permute present labels only within a precedence tie");
    u32 weights[N];
    for (u32 i = 0u; i < N; i++) {
      weights[i] = 1u;
    }
    fof_kbo_weights(cls, 2, NULL, 0u, 0u, FOF_KWS_PRECEDENCE, rank, weights, N);
    exact = 1;
    for (u32 i = 0u; i < N; i++) {
      u32 want = 1u;
      if (freq[i] != 0u) {
        for (u32 j = 0u; j < N; j++) {
          want += freq[j] != 0u && rank[j] < rank[i];
        }
      }
      exact &= weights[i] == want;
    }
    check(exact, "precedence weights", "compact ranks over occupied labels only");
  }
  fol_clause_free(g);
  fol_clause_free(a);
}

static void test_clausal_precedence(void) {
  thvm_init();
  enum { COMMON = 1u, RARE = 2u, UNIT = 3u, GOAL = 4u, LABELS = 5u };
  test_symbol_rollback();
  test_symbol_order();
  test_intro_precedence();
  test_precedence_runs();
  Term common = term_new_ctr(COMMON, NULL, 0u);
  Term rare = term_new_ctr(RARE, (Term[]){common, common}, 2u);
  Term unit = term_new_ctr(UNIT, (Term[]){common}, 1u);
  Term goal = term_new_ctr(GOAL, NULL, 0u);
  FolClause *background = fol_clause_new(2u);
  background->lits[0].atom = rare;
  background->lits[1].atom = common;
  FolClause *fact = fol_clause_new(1u);
  fact->lits[0].atom = unit;
  FolClause *target = fol_clause_new(2u);
  target->lits[0].atom = goal;
  target->lits[1].atom = common;
  FolClause *clauses[] = {background, fact, target};
  u8 goals[] = {0u, 0u, 1u};
  u32 ranks[LABELS];
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[RARE] > ranks[COMMON], "clausal frequency", "rare symbols rank higher");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_REVERSE_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[COMMON] > ranks[RARE], "clausal reverse frequency", "common symbols rank higher");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_ARITY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[RARE] > ranks[UNIT] && ranks[UNIT] > ranks[GOAL],
        "clausal arity", "higher arity ranks higher");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_REVERSE_ARITY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[GOAL] > ranks[UNIT] && ranks[UNIT] > ranks[RARE],
        "clausal reverse arity", "lower arity ranks higher");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_ARITY, FOF_SPB_GOAL_THEN_UNITS, ranks, LABELS);
  check(ranks[COMMON] > ranks[GOAL] && ranks[GOAL] > ranks[UNIT] && ranks[UNIT] > ranks[RARE],
        "clausal goal then units", "tier first and unit membership breaks ties among goal symbols");
  // Vampire's other sp values: COMMON occurs 5 times, the others once; the
  // clause lengths weigh COMMON 9, RARE and GOAL 2, UNIT 1.
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_UNARY_FIRST, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[UNIT] > ranks[RARE] && ranks[RARE] > ranks[GOAL] && ranks[GOAL] > ranks[COMMON],
        "clausal unary first", "unary greatest, then arity, then rare");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_UNARY_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[UNIT] > ranks[GOAL] && ranks[UNIT] > ranks[RARE] && ranks[RARE] > ranks[COMMON],
        "clausal unary frequency", "unary greatest, then rare");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_CONST_MAX, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[GOAL] > ranks[RARE] && ranks[COMMON] > ranks[RARE] && ranks[RARE] > ranks[UNIT],
        "clausal const max", "constants greatest, then arity");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_CONST_MIN, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[UNIT] > ranks[RARE] && ranks[RARE] > ranks[GOAL] && ranks[RARE] > ranks[COMMON],
        "clausal const min", "constants least, then reverse arity");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_CONST_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[RARE] > ranks[GOAL] && ranks[UNIT] > ranks[GOAL] && ranks[GOAL] > ranks[COMMON],
        "clausal const frequency", "constants least, then rare");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[GOAL] > ranks[UNIT], "clausal frequency tie", "equal counts keep label order");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_WEIGHTED_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  check(ranks[UNIT] > ranks[GOAL] && ranks[GOAL] > ranks[COMMON],
        "clausal weighted frequency", "occurrences weighed by clause length");
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_REVERSE_WEIGHTED_FREQUENCY, FOF_SPB_NONE, ranks,
                        LABELS);
  check(ranks[COMMON] > ranks[GOAL] && ranks[GOAL] > ranks[UNIT],
        "clausal reverse weighted frequency", "heavy occurrences greater");
  // Vampire's other kws values over the frequency precedence.
  u32 weights[LABELS];
  fof_symbol_precedence(clauses, goals, 3, NULL, FOF_SP_FREQUENCY, FOF_SPB_NONE, ranks, LABELS);
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(clauses, 3, NULL, 1u, 0u, FOF_KWS_INV_PRECEDENCE, ranks, weights, LABELS);
  check(weights[COMMON] == 4u && weights[GOAL] == 1u && weights[RARE] > weights[GOAL],
        "kws inverse precedence", "the greatest symbol weighs 1");
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(clauses, 3, NULL, 1u, 0u, FOF_KWS_FREQUENCY, ranks, weights, LABELS);
  check(weights[COMMON] == 5u && weights[RARE] == 1u, "kws frequency", "weight is the count");
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(clauses, 3, NULL, 1u, 0u, FOF_KWS_INV_FREQUENCY, ranks, weights, LABELS);
  check(weights[COMMON] == 1u && weights[RARE] == 5u, "kws inverse frequency", "rare symbols heavy");
  memset(weights, 0, sizeof weights);
  fof_kbo_weights(clauses, 3, NULL, 1u, 0u, FOF_KWS_INV_ARITY_SQUARED, ranks, weights, LABELS);
  check(weights[RARE] == 1u && weights[UNIT] == 4u && weights[COMMON] == 5u,
        "kws inverse arity squared", "max arity squared less arity squared, plus one");
  fol_clause_free(background);
  fol_clause_free(fact);
  fol_clause_free(target);
  test_input_precedence();
}

static void test_guard_predicate_encoding(void) {
  char why[512];
  setenv("THVM_TFF_GUARDS", "1", 1);
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  const char *sat_prob =
      "tff(s1_t,type,s1:$tType). tff(s2_t,type,s2:$tType)."
      "tff(a_t,type,a:s1). tff(b_t,type,b:s2). tff(c_t,type,c:s2)."
      "tff(ax1,axiom,! [X:s1] : X = a)."
      "tff(ax2,axiom,b != c).";
  char *erased = erase(sat_prob, why, sizeof why);
  check(erased != NULL && strstr(erased, "tag_s1(X)") != NULL &&
        strstr(erased, "tag_s1(a)).") != NULL &&
        strstr(erased, "tag_s1(X) =") == NULL &&
        strstr(erased, "tag_s1(a) = a") == NULL,
        "guard-predicate erase", "emits predicate guards without tag equations");
  free(erased);
  i10_arena_free();

  // Lifting a guard-predicate proof back to typed TFF.
  const char *thm_prob =
      "tff(s1_t,type,s1:$tType). tff(s2_t,type,s2:$tType)."
      "tff(a_t,type,a:s1). tff(b_t,type,b:s1). tff(c_t,type,c:s2)."
      "tff(ax1,axiom,! [X:s1] : X = a)."
      "tff(ax2,axiom,c = c)."
      "tff(goal,conjecture,b = a).";
  char *erased2 = erase(thm_prob, why, sizeof why);
  check(erased2 != NULL && g_prov_lift != NULL,
        "guard-predicate lift setup", "keeps signature for typed lift");
  if (erased2 != NULL && g_prov_lift != NULL) {
    const char *trace = "% SZS output start Proof for input\n"
        "fof(f0, axiom, ! [X] : (tag_s1(X) => X = a), file('input', ax1)).\n"
        "fof(f1, axiom, tag_s1(b), introduced(definition, [new_symbols(definition, [tag_s1])])).\n"
        "fof(f2, negated_conjecture, b != a, file('input', goal)).\n"
        "cnf(c0, plain, ~tag_s1(X) | X = a, inference(clausify, [status(thm)], [f0])).\n"
        "cnf(c1, plain, b = a, inference(resolution, [status(thm)], [c0, f1])).\n"
        "cnf(c2, plain, $false, inference(resolution, [status(thm)], [c1, f2])).\n"
        "% SZS output end Proof for input\n";
    char *lifted = tff_proof_lift(trace);
    check(lifted != NULL && strstr(lifted, "tag_s1") == NULL &&
          strstr(lifted, "tff(f1, plain, $true, introduced(tautology, []))") != NULL &&
          strstr(lifted, "tff(c0, plain, (! [X:s1] : X = a),") != NULL,
          "guard-predicate lift", "erases guard predicates and marks axioms tautology");
    free(lifted);
  }
  free(erased2);
  i10_arena_free();
  unsetenv("THVM_TFF_GUARDS");
}

static void test_int_bijection(void) {
  const char *prefix =
      "tff(b,type,box:$tType). tff(l,type,label:$tType)."
      "tff(d,type,d:label). tff(p,type,p:$int>box). tff(q,type,q:$int>box)."
      "tff(u,type,u:box>$int). tff(a,type,a:box). tff(k,type,k:$int)."
      "tff(one,axiom,! [X:label] : X=d). tff(neg,axiom,$less(k,0))."
      "tff(r,axiom,! [B:box] : p(u(B))=B).";
  const char *pairs[] = {
    "tff(i,axiom,! [I:$int] : u(p(I))=I).",
    "tff(i,axiom,! [I:$int] : I=u(p(I))).",
    "tff(i,axiom,! [I:$int] : u(q(I))=I).",
    "tff(i,axiom,! [I:$int] : u(p(I))=k).",
    "tff(i,axiom,! [I:$int] : u(p(I))!=I).",
    "tff(i,axiom,? [I:$int] : u(p(I))=I).",
    "tff(i,axiom,! [I:$int] : ($less(I,0) => u(p(I))=I)).",
    "tff(i,conjecture,! [I:$int] : u(p(I))=I).",
    "tff(i,axiom,! [I:$int] : u(p(I))=I). tff(f,type,f:$real). tff(v,axiom,$less(f,0.0)).",
    ""
  };
  for (int i = 0; i < (int)(sizeof pairs / sizeof pairs[0]); i++) {
    char text[1024], why[512];
    snprintf(text, sizeof text, "%s%s", prefix, pairs[i]);
    char *result = erase_with_relevance(text, why, sizeof why, (FofRelevance){.int_bijection = 1u});
    check(result && strstr(result, "tag_label") && !!strstr(result, "tag_box") == (i >= 2),
          "integer bijection", pairs[i]);
    free(result);
    i10_arena_free();
  }
}

static void test_chain_bijection(void) {
  const char *prefix =
      "tff(b,type,box:$tType). tff(c,type,crate:$tType). tff(t,type,top:$tType)."
      "tff(l,type,label:$tType). tff(d,type,d:label). tff(one,axiom,! [X:label] : X=d)."
      "tff(p,type,p:$int>box). tff(u,type,u:box>$int)."
      "tff(w,type,w:box>crate). tff(v,type,v:crate>box). tff(q,type,q:box>crate)."
      "tff(h,type,h:crate>top). tff(g,type,g:top>crate)."
      "tff(k,type,k:$int). tff(neg,axiom,$less(k,0))."
      "tff(a,axiom,! [X:top] : X=h(g(X))). tff(z,axiom,! [X:crate] : g(h(X))=X)."
      "tff(r,axiom,! [X:crate] : w(v(X))=X)."
      "tff(s,axiom,! [B:box] : p(u(B))=B).";
  const char *cases[] = {
    "tff(i,axiom,! [I:$int] : I=u(p(I))). tff(j,axiom,! [B:box] : v(w(B))=B).",
    "tff(i,axiom,! [I:$int] : I=u(p(I))). tff(j,axiom,! [B:box] : v(q(B))=B).",
    "tff(i,axiom,! [I:$int] : I=u(p(I))). tff(j,axiom,? [B:box] : v(w(B))=B).",
    "tff(i,axiom,! [I:$int] : I=u(p(I))). tff(j,conjecture,! [B:box] : v(w(B))=B).",
    "tff(j,axiom,! [B:box] : v(w(B))=B)."
  };
  for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
    for (int mode = 0; mode <= 2; mode++) {
      char text[2048], why[512];
      snprintf(text, sizeof text, "%s%s", prefix, cases[i]);
      char *result = erase_with_relevance(text, why, sizeof why, (FofRelevance){.int_bijection = mode});
      int tagged = mode != 2 || i != 0;
      check(result && strstr(result, "tag_label") &&
            !!strstr(result, "tag_box") == (mode == 0 || i == 4) &&
            !!strstr(result, "tag_crate") == tagged && !!strstr(result, "tag_top") == tagged,
            "chained integer bijection", cases[i]);
      free(result);
      i10_arena_free();
    }
  }
}

static void test_equivalence_polarity(void) {
  const char *input =
      "tff(set_t,type,set:$tType)."
      "tff(elt_t,type,elt:$tType)."
      "tff(m_t,type,m:(elt*set)>$o)."
      "tff(c_t,type,c:set>$int)."
      "tff(e_t,type,e:set)."
      "tff(single_t,type,s:elt>set)."
      "tff(single,axiom,![X:elt,Y:elt]:(m(X,s(Y)) <=> X=Y))."
      "tff(empty,axiom,![A:set]:((![Z:elt]: ~m(Z,A)) <=> A=e))."
      "tff(goal,conjecture,![A:set]:(c(A)=0 <=> A=e)).";
  for (int i = 0; i < 3; i++) {
    int split = i == 1;
    char why[512];
    char *result = erase_with_relevance(input, why, sizeof why, (FofRelevance){.tfa_iff = split});
    check(result && strstr(result, "tag_elt(X) = tag_elt(Y)"), "typed equivalence", "positive equation");
    check(result && strstr(result, "tag_elt(Z) = Z"), "typed equivalence", "witness guard");
    check(result && strstr(result, "tag_set(A) = e"), "typed equivalence", "positive set equation");
    check(result && !!strstr(result, "X = Y => m(X,s(Y))") == split, "typed equivalence", "negative equation");
    check(result && !!strstr(result, "e => (! [Z] : ~") == split, "typed equivalence", "universal copy");
    check(result && strstr(result, "c(A) = int_0 <=>"), "typed equivalence", "goal keeps the original connective");
    free(result);
    i10_arena_free();
  }
}

static void test_definition_polarity(void) {
  const char *uses[] = {
    "tff(g,conjecture,![A:$int]:(p(A) => r(A))).",
    "tff(g,conjecture,![A:$int]:p(A)).",
    "tff(g,conjecture,![A:$int]:(q(A) <=> p(A))).",
    "tff(g,axiom,![A:$int]:~p(A)).",
    "tff(g,axiom,![A:$int]:(p(A) <=> r(A))).tff(a,axiom,p(2)).",
    "tff(g,axiom,![A:$int]:(p(A) <= q(A))).",
    "tff(g,axiom,![A:$int]:(p(A) | ~p(1))).",
    "tff(g,axiom,![A:$int]:(r(A) <=> p(A))).tff(a,axiom,p(2))."
  };
  const int expected[] = {1, 2, 3, 2, 3, 1, 3, 3};
  for (size_t i = 0; i < sizeof uses / sizeof uses[0]; i++) {
    for (int mode = 2; mode >= 1; mode--) {
      char input[512], why[512];
      snprintf(input, sizeof input,
               "tff(p_t,type,p:$int>$o).tff(q_t,type,q:$int>$o).tff(r_t,type,r:$int>$o)."
               "tff(d,axiom,![X:$int]:(p(X) <=> q(X))).%s", uses[i]);
      char *result = erase_with_relevance(input, why, sizeof why, (FofRelevance){.tfa_iff = mode});
      int forward = result && strstr(result, "p(X) => q(X)");
      int reverse = result && strstr(result, "q(X) => p(X)");
      check((forward + 2 * reverse) == (mode == 2 ? expected[i] : 3),
            "typed definition", uses[i]);
      free(result);
      i10_arena_free();
    }
  }
}

static void test_simple_input(void) {
  const char *input =
      "tff(p_t,type,p:$int>$o)."
      "tff(source,axiom,! [X:$int,Y:$int] : p($sum($difference(X,$difference(Y,X)),$sum(2,3)))).";
  for (int i = 0; i < 3; i++) {
    char why[512];
    int simple = i == 1;
    char *result = erase_with_relevance(input, why, sizeof why, (FofRelevance){.tfa_simple = simple});
    check(result && strstr(result, "int_5"), "simple input", "fold the ground sum in both modes");
    check(result && !!strstr(result, "int_sum(X,int_neg(int_sum(Y,int_neg(X))))") == simple,
          "simple input", "preserve the nested difference only on the explicit lane");
    check(result && !!strstr(result, "int_product(int_2,X)") == !simple,
          "simple input", "ordinary polynomial normalization survives a lane change");
    free(result);
    i10_arena_free();
  }
}

static void test_integer_growth(void) {
  const char *prefix =
      "tff(b,type,box:$tType). tff(c,type,crate:$tType). tff(l,type,label:$tType)."
      "tff(d,type,d:label). tff(one,axiom,! [X:label] : X=d)."
      "tff(w,type,w:box>crate). tff(v,type,v:crate>box)."
      "tff(r,axiom,! [X:crate] : w(v(X))=X). tff(s,axiom,! [X:box] : v(w(X))=X)."
      "tff(g,type,g:(label*box)>$int). tff(h,type,h:(label*box)>$int)."
      "tff(f,type,f:(label*box)>box). tff(u,type,u:box>box). tff(z,type,z:box>$int).";
  const char *cases[] = {
    "tff(i,axiom,! [A:label] : ((A=d) & ! [X:box] : g(A,f(A,X))=$sum(1,g(A,X)))).",
    "tff(i,axiom,! [A:label,X:box] : $sum(g(A,X),2)=g(A,f(A,X))).",
    "tff(i,axiom,! [X:box] : z(u(X))=$sum(z(X),1)).",
    "tff(i,axiom,! [A:label,X:box] : g(A,f(A,X))=$sum(0,g(A,X))).",
    "tff(i,axiom,! [A:label,X:box] : h(A,f(A,X))=$sum(1,g(A,X))).",
    "tff(i,axiom,! [A:label,B:label,X:box] : g(B,f(A,X))=$sum(1,g(A,X))).",
    "tff(i,axiom,! [A:label,X:box] : g(A,f(A,X))!=$sum(1,g(A,X))).",
    "tff(i,axiom,? [A:label,X:box] : g(A,f(A,X))=$sum(1,g(A,X))).",
    "tff(i,axiom,! [A:label,X:box] : (A!=d => g(A,f(A,X))=$sum(1,g(A,X)))).",
    "tff(i,conjecture,! [A:label,X:box] : g(A,f(A,X))=$sum(1,g(A,X))).",
    "tff(i,axiom,! [A:label,X:box] : g(A,f(A,X))=$product(1,g(A,X))).",
    "tff(i,axiom,! [X:box] : z(u(X))=$sum(z(X),1)). tff(y,type,y:$real). tff(a,axiom,$less(y,0.0))."
  };
  for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
    for (int mode = 2; mode <= 3; mode++) {
      char text[2048], why[512];
      snprintf(text, sizeof text, "%s%s", prefix, cases[i]);
      char *result = erase_with_relevance(text, why, sizeof why, (FofRelevance){.int_bijection = mode});
      int tagged = mode != 3 || i >= 3;
      check(result && strstr(result, "tag_label") && !!strstr(result, "tag_box") == tagged &&
            !!strstr(result, "tag_crate") == tagged, "integer growth", cases[i]);
      free(result);
      i10_arena_free();
    }
  }
}

static void test_native_sort_encoding(void) {
  char why[512];
  setenv("THVM_TFF_GUARDS", "2", 1);
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  g_cli_want_proof = 1;
  // 1. Multi-sorted retraction equation keeps unit shape and the side X bare:
  // the search rewrites with X only terms of its sort (fol_sort_rewrites).
  const char *retract_prob =
      "tff(s1_t,type,s1:$tType). tff(s2_t,type,s2:$tType)."
      "tff(i_t,type,i:s1 > s2). tff(j_t,type,j:s2 > s1)."
      "tff(a_t,type,a:s1). tff(b_t,type,b:s1)."
      "tff(ax1,axiom,! [X:s1] : j(i(X)) = X)."
      "tff(ax2,axiom,i(a) = i(b))."
      "tff(goal,conjecture,a = b).";
  char *erased = erase(retract_prob, why, sizeof why);
  check(erased != NULL && strstr(erased, "tag_") == NULL &&
        strstr(erased, "thvm_eq_1(") != NULL &&
        strstr(erased, "thvm_eq_2(") != NULL,
        "native sort erase", "emits distinct sort-indexed equalities and no tags");
  free(erased);
  i10_arena_free();
  tff_native_reset();
  unsetenv("THVM_TFF_GUARDS");

  // 2. End-to-end refutation + typed proof lift on retraction problem.
  setenv("THVM_TFF_GUARDS", "2", 1);
  setenv("THVM_ATP_FOF_SUP", "1", 1);
  setenv("THVM_ATP_FOF_SUP_ONLY", "vamp-lrg", 1);
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  char path[128] = "/tmp/thvm_tff_native_XXXXXX";
  int fd = mkstemp(path);
  if (fd >= 0) {
    (void)write(fd, retract_prob, strlen(retract_prob));
    close(fd);
    char status[64];
    run_status(path, 10, 1, NULL, status, sizeof status);
    check(strcmp(status, "Theorem") == 0 &&
          strstr(g_run_out, "tag_") == NULL &&
          strstr(g_run_out, "thvm_eq_") == NULL &&
          strstr(g_run_out, "\nfof(") == NULL &&
          strstr(g_run_out, "\ncnf(") == NULL &&
          strstr(g_run_out, "tff(") != NULL,
          "native sort theorem + typed lift",
          "proves retraction theorem and lifts cleanly to pure TFF without thvm_eq_");
    unlink(path);
  }

  // 3. Soundness check: 1-element sort s1 must NOT collapse 2-element sort s2.
  const char *sound_prob =
      "tff(s1_t,type,s1:$tType). tff(s2_t,type,s2:$tType)."
      "tff(a_t,type,a:s1). tff(b_t,type,b:s2). tff(c_t,type,c:s2)."
      "tff(ax1,axiom,! [X:s1, Y:s1] : X = Y)."
      "tff(ax2,axiom,a = a)."
      "tff(ax3,axiom,b != c).";
  char path2[128] = "/tmp/thvm_tff_native_snd_XXXXXX";
  int fd2 = mkstemp(path2);
  if (fd2 >= 0) {
    (void)write(fd2, sound_prob, strlen(sound_prob));
    close(fd2);
    char status[64];
    run_status(path2, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "Unsatisfiable") != 0 &&
          strcmp(status, "Theorem") != 0,
          "native sort soundness",
          "1-element sort s1 never refutes distinct constants in sort s2");
    unlink(path2);
  }
  unsetenv("THVM_TFF_GUARDS");
  unsetenv("THVM_ATP_FOF_SUP");
  unsetenv("THVM_ATP_FOF_SUP_ONLY");
  unsetenv("THVM_ATP_TYPED_PROOF");
}

static void test_thf_trivial_tautology_sat(void) {
  // 1. Tautological TH0 axiom-only problem must report Satisfiable.
  const char *taut = "thf(thm, axiom, ! [X: $o] : (X | ~ X)).\n";
  char p1[128] = "/tmp/thvm_thf_taut_XXXXXX";
  int fd1 = mkstemp(p1);
  if (fd1 >= 0) {
    (void)write(fd1, taut, strlen(taut));
    close(fd1);
    char status[64];
    run_status(p1, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "Satisfiable") == 0,
          "thf tautology sat",
          "axiom-only tautological TH0 reports Satisfiable");
    unlink(p1);
  }
  // 2. Non-tautological (contradictory) TH0 axiom must NOT report Satisfiable.
  const char *unsat = "thf(c_t, type, c: $o). thf(a1, axiom, c). thf(a2, axiom, ~ c).\n";
  char p2[128] = "/tmp/thvm_thf_unsat_XXXXXX";
  int fd2 = mkstemp(p2);
  if (fd2 >= 0) {
    (void)write(fd2, unsat, strlen(unsat));
    close(fd2);
    char status[64];
    run_status(p2, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "Satisfiable") != 0,
          "thf contradictory not sat",
          "contradictory TH0 does not claim Satisfiable");
    unlink(p2);
  }
}

static void test_tfa_arith_countermodel(void) {
  // 1. ARI088_1-style universally quantified TFA conjecture with counterexample X=0, Y=8.
  const char *csa1 =
    "tff(c, conjecture, ! [X: $int, Y: $int] : ($sum(X, Y) = 8 => (X = 4 & Y = 4))).\n";
  char p1[128] = "/tmp/thvm_tfa_csa1_XXXXXX";
  int fd1 = mkstemp(p1);
  if (fd1 >= 0) {
    (void)write(fd1, csa1, strlen(csa1));
    close(fd1);
    char status[64];
    run_status(p1, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "CounterSatisfiable") == 0,
          "tfa countermodel universal",
          "ARI088-style pure-arithmetic conjecture reports CounterSatisfiable");
    unlink(p1);
  }
  // 2. ARI644_1-style constant-bearing Euclidean division counterexample a=2, b=-2.
  const char *csa2 =
    "tff(a_t, type, a: $int). tff(b_t, type, b: $int).\n"
    "tff(c, conjecture, (a != 0) => $lesseq($quotient_e(b, $product(a, a)), b)).\n";
  char p2[128] = "/tmp/thvm_tfa_csa2_XXXXXX";
  int fd2 = mkstemp(p2);
  if (fd2 >= 0) {
    (void)write(fd2, csa2, strlen(csa2));
    close(fd2);
    char status[64];
    run_status(p2, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "CounterSatisfiable") == 0,
          "tfa countermodel quotient_e",
          "ARI644-style quotient_e conjecture reports CounterSatisfiable");
    unlink(p2);
  }
  // 3. Axiom-only pure arithmetic existential must report Satisfiable.
  const char *sat1 = "tff(a, axiom, ? [X: $int] : $sum(X, 3) = 10).\n";
  char p3[128] = "/tmp/thvm_tfa_sat1_XXXXXX";
  int fd3 = mkstemp(p3);
  if (fd3 >= 0) {
    (void)write(fd3, sat1, strlen(sat1));
    close(fd3);
    char status[64];
    run_status(p3, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "Satisfiable") == 0,
          "tfa model existential axiom",
          "existential pure-arithmetic axiom reports Satisfiable");
    unlink(p3);
  }
  // 4. Valid TFA theorem must NEVER report CounterSatisfiable.
  const char *thm1 =
    "tff(c, conjecture, ! [X: $int, Y: $int] : ($sum(X, Y) = $sum(Y, X))).\n";
  char p4[128] = "/tmp/thvm_tfa_thm1_XXXXXX";
  int fd4 = mkstemp(p4);
  if (fd4 >= 0) {
    (void)write(fd4, thm1, strlen(thm1));
    close(fd4);
    char status[64];
    run_status(p4, 5, 0, NULL, status, sizeof status);
    check(strcmp(status, "Theorem") == 0,
          "tfa valid theorem not csa",
          "valid arithmetic theorem reports Theorem, not CounterSatisfiable");
    unlink(p4);
  }
}

static void test_clausal_tgt(void) {
  const char *prob =
    "tff(s_t, type, s: $tType).\n"
    "tff(a_t, type, a: s).\n"
    "tff(f_t, type, f: s > s).\n"
    "tff(g_t, type, g: s > s).\n"
    "tff(a1, axiom, ! [X: s] : f(X) = g(X)).\n"
    "tff(a2, axiom, ! [X: s] : g(g(X)) = X).\n"
    "tff(c, conjecture, f(f(a)) = a).\n";
  char p[128] = "/tmp/thvm_tgt_tff_XXXXXX";
  int fd = mkstemp(p);
  if (fd < 0) {
    return;
  }
  (void)write(fd, prob, strlen(prob));
  close(fd);
  setenv("THVM_ATP_TYPED_PROOF", "1", 1);
  setenv("THVM_ATP_FOF_SUP", "1", 1);
  setenv("THVM_ATP_FOF_SUP_ONLY", "sup-av", 1);
  setenv("THVM_FOL_TGT", "1", 1);
  char status[64];
  run_status(p, 5, 1, NULL, status, sizeof status);
  unsetenv("THVM_ATP_TYPED_PROOF");
  unsetenv("THVM_ATP_FOF_SUP");
  unsetenv("THVM_ATP_FOF_SUP_ONLY");
  unsetenv("THVM_FOL_TGT");
  check(strcmp(status, "Theorem") == 0,
        "clausal tgt theorem", "--fol-tgt=1 proves typed equational conjecture");
  check(strstr(g_run_out, "introduced(definition, [new_symbols(definition, [") != NULL,
        "clausal tgt definition leaf", "--fol-tgt=1 emits introduced(definition) leaf");
  check(strstr(g_run_out, "tff(proof_witness_") != NULL && strstr(g_run_out, "\ncnf(") == NULL,
        "clausal tgt typed lift", "--fol-tgt=1 proof lifts cleanly to typed tff records");
  unlink(p);
}

// u(2, c) = 4c + 3 by unfolding a recursive definition (tfa/recursive.p):
// one LPO slice proves it at once with the arithmetic symbols lowest in
// the precedence and each comparison N > 0 below the equation it guards.
static void test_tfa_recursive_lpo(void) {
  char path[1024];
  data_path("tfa/recursive.p", path, sizeof path);
  setenv("THVM_ATP_FOF_SUP", "1", 1);
  setenv("THVM_ATP_FOF_SUP_ONLY", "vamp-lpo-n10", 1);
  char status[64];
  run_status(path, 3, 0, NULL, status, sizeof status);
  unsetenv("THVM_ATP_FOF_SUP");
  unsetenv("THVM_ATP_FOF_SUP_ONLY");
  check(strcmp(status, "Theorem") == 0, "tfa recursive definition",
        "vamp-lpo-n10 alone proves tfa/recursive.p within 3 s");
}

// The TFA stage lists name attempts of FOF_SUP_VAMP and FOF_SUP_TFA_NOAX;
// a renamed attempt would drop out of its stage without a trace.
static void test_tfa_stage_picks(void) {
  FofPpCfg out[4];
  size_t n = fof_sup_picks(FOF_SUP_TFA_AX2, sizeof FOF_SUP_TFA_AX2 / sizeof FOF_SUP_TFA_AX2[0], out);
  check(n == sizeof FOF_SUP_TFA_AX2 / sizeof FOF_SUP_TFA_AX2[0], "tfa stage picks",
        "every attempt of the no-axiom stage list resolves");
  check(n > 0 && strcmp(out[0].name, FOF_SUP_TFA_AX2[0].name) == 0 &&
        out[0].share == FOF_SUP_TFA_AX2[0].share && out[0].lpo == 1,
        "tfa stage picks", "a pick keeps the attempt's settings and takes the pick's share");
  n = fof_sup_picks(FOF_SUP_TFA_NAT, sizeof FOF_SUP_TFA_NAT / sizeof FOF_SUP_TFA_NAT[0], out);
  check(n == sizeof FOF_SUP_TFA_NAT / sizeof FOF_SUP_TFA_NAT[0], "tfa stage picks",
        "every attempt of the native-guard stage list resolves");
  FofPick bad = {"no-such-attempt", 1.0};
  check(fof_sup_picks(&bad, 1u, out) == 0u, "tfa stage picks", "an unknown name picks nothing");
}

// A $real numeral prints as a decimal when one of at most 60 digits
// holds it; the search can compute others (1/3, 1/2^100), which have no
// text, so a proof that names them keeps its untyped form.
static void test_real_numeral_text(void) {
  if (setjmp(g_i10_jb) != 0) {
    check(0, "real numeral text", "formatting failed");
    return;
  }
  TaNum eighths = {TA_REAL, 3, 8};
  const char *t = tff_proof_real_text(&eighths);
  check(t != NULL && strcmp(t, "\x03" "0.375") == 0, "real numeral text", "3/8 prints 0.375");
  TaNum neg = {TA_REAL, -5, 2};
  t = tff_proof_real_text(&neg);
  check(t != NULL && strcmp(t, "\x03" "-2.5") == 0, "real numeral text", "-5/2 prints -2.5");
  TaNum third = {TA_REAL, 1, 3};
  check(tff_proof_real_text(&third) == NULL, "real numeral text", "1/3 has no decimal");
  TaNum tiny = {TA_REAL, 1, (ta_i128)1 << 100};
  check(tff_proof_real_text(&tiny) == NULL, "real numeral text", "1/2^100 needs 100 places");
  TaNum wide = {TA_REAL, ((ta_i128)1 << 120) + 1, 16};
  check(tff_proof_real_text(&wide) == NULL, "real numeral text", "scaling past 128 bits");
}

// The translation's passes give a record they leave as it is back as the
// same formula, not a copy: HWV088_2's 29 MB of mostly propositional
// records, copied once per pass, ran past the embedded allocator's 1 GB.
static void test_passes_share(void) {
  const char *text =
    "tff(s_type,type,s:$tType). tff(c_decl,type,c:s). tff(n_decl,type,n:$int)."
    "tff(p_decl,type,p:s>$o). tff(q_decl,type,q:(s*s)>$o). tff(f_decl,type,f:s>s)."
    "tff(r_decl,type,r:$int>$o)."
    "tff(plain,axiom,![X:s]:(p(X) <=> (~q(X,f(c)) | f(X) = c)))."
    "tff(arith,axiom,r($sum(n,1))).";
  char why[256];
  char *out = erase(text, why, sizeof why);
  check(out != NULL, "passes share", why);
  // The arena stays for the search's numerals and the proof lift, but the
  // records' nodes are freed once written out.
  check(out == NULL || (g_i10_arena != NULL && g_i10_nodes == NULL), "passes share",
        "the erasure keeps the records' nodes");
  free(out);
  g_te_keep_nodes = 1;
  out = erase(text, why, sizeof why);
  g_te_keep_nodes = 0;
  if (out == NULL) {
    return;
  }
  const I10Input *plain = NULL;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    if (strcmp(in->tag, "plain") == 0) {
      plain = in;
    }
  }
  check(g_cli_tfa && plain != NULL, "passes share", "the problem reads as TFA with its record");
  if (g_cli_tfa && plain != NULL) {
    check(tf_form(plain->f) == plain->f, "passes share", "the FOOL translation copies the record");
    check(ta_rw(plain->f) == plain->f, "passes share", "the arithmetic rewriting copies the record");
    g_tn_changed = 0;
    check(tn_form(plain->f) == plain->f && !g_tn_changed, "passes share",
          "the normalization copies the record");
  }
  free(out);
}

// The arithmetic pass's Skolem names (g_tv_sk) live in the arena the next
// erasure frees.  The witness proof of an existential conjecture reads them
// before that problem's pass runs (tv_setup), so the erasure forgets them:
// a kernel that solved a problem whose axiom tv_setup Skolemizes, then a
// typed problem, read the first one's freed names.
static void test_skolem_names_reset(void) {
  const char *skolemized =
    "tff(ax,axiom,![X:$int]:?[Y:$int]:$less(X,Y))."
    "tff(goal,conjecture,$less(1,2)).";
  const char *typed =
    "tff(s_type,type,s:$tType). tff(c_decl,type,c:s). tff(p_decl,type,p:s>$o)."
    "tff(ax,axiom,![X:s]:p(X)). tff(goal,conjecture,p(c)).";
  char why[256];
  char *out = erase(skolemized, why, sizeof why);
  check(out != NULL, "skolem names reset", why);
  check(g_tv_sk.n > 0, "skolem names reset", "the arithmetic pass Skolemizes the axiom");
  free(out);
  out = erase(typed, why, sizeof why);
  check(out != NULL, "skolem names reset", why);
  check(g_tv_sk.n == 0, "skolem names reset", "the next erasure keeps the earlier problem's Skolem names");
  free(out);
}

static void test_arithmetic_sources(void) {
  const char *path = g_cli_probpath;
  char *proof = g_cli_prepass_proof;
  int want = g_cli_want_proof;
  g_cli_probpath = "input";
  g_cli_want_proof = 1;
  const char *declarations =
    "tff(f_type,type,f:$int>$int). tff(g_type,type,g:$int>$int)."
    "tff(p_type,type,p:$int>$o). tff(shared,axiom,![X:$int]:p(X)).";
  const char *goal = "tff(goal,conjecture,f(7)=g(7)).";
  const char *plain = "tff(shared,axiom,![X:$int]:f(X)=g(X)).";
  const char *shift = "tff(shared,axiom,![X:$int]:$sum(f(X),1)=$sum(g(X),1)).";
  for (int pass = 0; pass < 3; pass++) {
    char text[1024], why[512];
    snprintf(text, sizeof text, "%s%s%s%s", pass == 1 ? LIST : "",
             declarations, pass == 1 ? shift : plain, goal);
    g_cli_prepass_proof = NULL;
    char *out = erase(text, why, sizeof why);
    check(out && g_cli_tf1 == (pass == 1), "arithmetic source profile", why);
    const char *source = pass == 1
      ? "inference(theory_normalization, [status(thm)], [file('input', shared)])"
      : ", file('input', shared)).";
    check(g_cli_prepass_proof && strstr(g_cli_prepass_proof, source) &&
          !strstr(g_cli_prepass_proof, "p(X)") && strstr(g_cli_prepass_proof, "inference(instantiation,"),
          "arithmetic source identity", "each solve uses its own second axiom and normalization");
    free(out);
    free(g_cli_prepass_proof);
  }
  g_cli_prepass_proof = proof;
  g_cli_probpath = path;
  g_cli_want_proof = want;
}

static void test_fallback_sources(void) {
  const char *path = g_cli_probpath;
  char *proof = g_cli_prepass_proof;
  int want = g_cli_want_proof;
  g_cli_probpath = "input";
  for (int pass = 0; pass < 3; pass++) {
    const char *second = pass == 2 ? "other" : "shared";
    const char *goal = pass == 1 ? "" : "tff(goal,conjecture,f(7)=h(7)).";
    const char *tail = pass == 1 ? "$sum(f(7),1)!=$sum(g(7),1)" : "$sum(g(7),1)=$sum(h(7),1)";
    char text[1024], why[512];
    snprintf(text, sizeof text,
             "tff(ft,type,f:$int>$int). tff(gt,type,g:$int>$int). tff(ht,type,h:$int>$int)."
             "tff(drop,axiom,1=1). tff(shared,axiom,f(7)=g(7)). tff(%s,axiom,%s). %s",
             second, tail, goal);
    g_cli_prepass_proof = NULL;
    g_cli_want_proof = 0;
    char *ordinary = erase(text, why, sizeof why);
    g_cli_want_proof = 1;
    char *out = erase(text, why, sizeof why);
    check(ordinary && out && !strcmp(ordinary, out) && !strstr(out, "fof(drop,"),
          "fallback source records", "proof metadata preserves the erased input and skips a true axiom");
    const char *decision = pass == 1 ? "arith_unsat" : "goal";
    const char *citation = prov_intro_at(decision, 3);
    char normalized[240], expected[512];
    snprintf(normalized, sizeof normalized,
             "inference(theory_normalization, [status(thm)], [file('input', %s)])", second);
    snprintf(expected, sizeof expected,
             "inference(arithmetic_decision, [status(thm)], [%sfile('input', shared), %s])",
             pass == 1 ? "" : "file('input', goal), ", normalized);
    check(citation && !strcmp(citation, expected), "fallback decision sources",
          "each used input occurs once, with its own normalization and in first-use order");
    ProvRec *saved = g_prov_rec;
    int saved_n = g_prov_nrec;
    ProvRec records[] = {
      {.name = "shared", .role = "axiom", .text = "a", .nnf = "a", .input = 1},
      {.name = (char *)second, .role = "axiom", .text = "b", .nnf = "b", .input = 2}
    };
    g_prov_rec = records;
    g_prov_nrec = 2;
    char *buf = NULL;
    size_t n = 0;
    FILE *stream = open_memstream(&buf, &n);
    int emitted = stream && prov_emit_rec(stream, 1) && prov_emit_rec(stream, 0);
    if (stream) {
      fclose(stream);
    }
    snprintf(expected, sizeof expected, "fof(f1, axiom, b, %s).", normalized);
    check(emitted && buf && strstr(buf, expected) &&
          strstr(buf, "fof(f0, axiom, a, file('input', shared))."),
          "fallback FOF sources", "emission order cannot transfer normalization to a namesake");
    g_prov_rec = saved;
    g_prov_nrec = saved_n;
    free(buf);
    free(ordinary);
    free(out);
    free(g_cli_prepass_proof);
  }
  g_cli_prepass_proof = proof;
  g_cli_probpath = path;
  g_cli_want_proof = want;
}

static void test_certificate_division(void) {
  const ta_i128 wide = (ta_i128)1 << 80;
  for (int sign = -1; sign <= 1; sign += 2) {
    TaNum value = {TA_INT, sign * (wide + 1), 1};
    TnPoly *row = tn_const(TA_INT, value);
    const TnPoly *rounded = tc_div(row, 2, 1);
    check(rounded && rounded->n == 1 && rounded->m[0]->c.n == sign * (wide / 2) - (sign < 0),
          "certificate rounding", "floor uses the full accumulated coefficient");
    check(tc_div(row, 2, 0) == NULL, "certificate cut", "the constant must divide exactly");
    value.n = sign * wide;
    const TnPoly *exact = tc_div(tn_const(TA_INT, value), 2, 0);
    check(exact && exact->n == 1 && exact->m[0]->c.n == sign * (wide / 2),
          "certificate cut", "exact division preserves high bits");
  }
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--fallback-sources") == 0) {
    test_fallback_sources();
    printf("test_atp_tff --fallback-sources: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 2 && strcmp(argv[1], "--arithmetic-sources") == 0) {
    test_arithmetic_sources();
    printf("test_atp_tff --arithmetic-sources: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  // --arithmetic-facts [FIRST COUNT] tests other sets, or more of them.
  if ((argc == 2 || argc == 4) && strcmp(argv[1], "--arithmetic-facts") == 0) {
    test_arithmetic_facts(argc == 4 ? atoi(argv[2]) : 0, argc == 4 ? atoi(argv[3]) : 400);
    printf("test_atp_tff --arithmetic-facts: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 2 && strcmp(argv[1], "--proof-lift") == 0) {
    test_int_bijection();
    test_chain_bijection();
    test_equivalence_polarity();
    test_definition_polarity();
    test_simple_input();
    test_integer_growth();
    test_certificate_division();
    test_typed_avatar();
    test_typed_skolem_function();
    test_typed_equality_resolution();
    test_typed_tfa_clausal();
    test_typed_dead_skolem_prune();
    test_typed_ground_avatar_inline();
    test_typed_resolution_factor();
    printf("test_atp_tff --proof-lift: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 2 && strcmp(argv[1], "--prepared-ueq") == 0) {
    test_prepared_ueq();
    printf("test_atp_tff --prepared-ueq: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 2 && strcmp(argv[1], "--precedence") == 0) {
    test_clausal_precedence();
    printf("test_atp_tff --precedence: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 3 && strcmp(argv[1], "--erase") == 0) {
    return print_erased(argv[2]);
  }
  if (argc == 2 && strcmp(argv[1], "--sine") == 0) {
    test_sine_selection();
    test_sine_levels();
    test_sine_symbol_levels();
    test_sine_level_saturation();
    printf("test_atp_tff --sine: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  if (argc == 2 && strcmp(argv[1], "--fmb-function") == 0) {
    test_fmb_function();
    printf("test_atp_tff --fmb-function: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  test_fmb_function();
  test_erase();
  test_runs();
  test_proof_leaves();
  test_decision_memo();
  test_prepared_ueq();
  test_typed_schedule();
  test_sine_selection();
  test_ranges();
  test_sine_levels();
  test_sine_symbol_levels();
  test_sine_level_saturation();
  test_mepo_selection();
  test_polymorphic_mepo();
  test_monotyped_mepo();
  test_monotyped_sine();
  test_typed_avatar();
  test_typed_skolem_function();
  test_typed_equality_resolution();
  test_typed_tfa_clausal();
  test_typed_dead_skolem_prune();
  test_typed_ground_avatar_inline();
  test_typed_resolution_factor();
  test_clausal_precedence();
  test_guard_predicate_encoding();
  test_int_bijection();
  test_chain_bijection();
  test_equivalence_polarity();
  test_definition_polarity();
  test_simple_input();
  test_integer_growth();
  test_native_sort_encoding();
  test_thf_trivial_tautology_sat();
  test_tfa_arith_countermodel();
  test_clausal_tgt();
  test_real_numeral_text();
  test_tfa_recursive_lpo();
  test_tfa_stage_picks();
  test_passes_share();
  test_skolem_names_reset();
  test_release_keeps_tables();
  test_renamed_names();
  test_long_chain();
  test_arithmetic_facts(0, 400);
  test_arithmetic_sources();
  test_fallback_sources();
  printf("test_atp_tff: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
