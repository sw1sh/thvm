// Higher-order input (tools/atp_cli/thf_read.c and thf_encode.c): the TF0
// encoding of TH0 (application symbols per function type, first-order
// symbols at each constant's least arity, lambda lifting, pointwise
// equations, extensionality axioms, the connectives as terms), the
// refusals outside TH0, and FindProof's SZS status on the problems of
// tests/atp/data/thf/ (direct runs, each in a forked child).  The soundness
// cases: bools_differ.p and lift_free_var.p are false, and the encoding
// cannot certify models. Direct finite interpretations are checked on
// the original THF, separately from the encoding.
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

// The TF0 encoding of a problem, or NULL with the give-up reason in why.
static char *encode(const char *text, char *why, size_t cap) {
  jmp_buf jb;
  why[0] = '\0';
  g_tp_giveup_trap = &jb;
  if (setjmp(jb) != 0) {
    g_tp_giveup_trap = NULL;
    snprintf(why, cap, "%s", g_tp_giveup_trap_why);
    return NULL;
  }
  char *out = thf_encode_tff(strdup(text));
  g_tp_giveup_trap = NULL;
  return out;
}

typedef struct {
  const char *name;
  const char *in;
  const char *has[6];
  const char *lacks[4];
} EncodeCase;

static const EncodeCase k_encode[] = {
  {"polymorphic symbols keep their instances separate",
   "thf(t,type,t:$tType). thf(list_type,type,list:$tType>$tType)."
   "thf(id_type,type,id:!>[A:$tType]:(A>A))."
   "thf(id_ax,axiom,![A:$tType,X:A]:((id @ A @ X)=X))."
   "thf(x_type,type,x:list @ t). thf(y_type,type,y:$i)."
   "thf(goal,conjecture,(((id @ (list @ t) @ x)=x)&((id @ $i @ y)=y))).",
   {", type, th1_sort_", ", type, th1_symbol_0_0:", ", type, th1_symbol_0_1:",
    "tff(th1_instance_", "tff(goal, conjecture,"},
   {"!>"}},
  {"explicit equality and quantifier types",
   "thf(t_type,type,t:$tType)."
   "thf(goal,conjecture,(!! @ t @ (^ [X:t] : (@= @ t @ X @ X)))).",
   {"tff(goal, conjecture, (! [X: t] : (X = X)))."}, {NULL}},
  {"a constant always fully applied stays first-order",
   "thf(r_type, type, r: $i > $i > $o). thf(a_type, type, a: $i)."
   "thf(g, conjecture, ? [X: $i] : (r @ X @ a)).",
   {"tff(g, conjecture, (? [X: $i] : r(X, a))).\n",
    "r: ($i * $i) > $o).\n", "a: $i).\n"},
   {"app_", "fn_", "extensionality"}},
  {"a constant used as a value goes through app",
   "thf(f_type, type, f: $i > $i). thf(a_type, type, a: $i)."
   "thf(h_type, type, h: ($i > $i) > $i)."
   "thf(ax, axiom, (h @ f) = (f @ a)).",
   {"tff(ax, axiom, (h(f) = app_i_i(f, a))).\n",
    "fn_i_i: $tType).\n", "app_i_i: (fn_i_i * $i) > $i).\n",
    "f: fn_i_i).\n", "h: fn_i_i > $i).\n",
    "tff(extensionality_fn_i_i, axiom, (! [F: fn_i_i] : (! [G: fn_i_i] : "
    "((! [X: $i] : (app_i_i(F, X) = app_i_i(G, X))) => (F = G))))).\n"},
   {NULL}},
  {"a variable of function type is applied through app",
   "thf(p_type, type, p: $i > $o). thf(a_type, type, a: $i)."
   "thf(ax, axiom, ! [P: $i > $o] : ((P @ a) => (p @ a))).",
   {"tff(ax, axiom, (! [P: fn_i_o] : (app_i_o(P, a) => p(a)))).\n",
    "app_i_o: (fn_i_o * $i) > $o).\n",
    "((! [X: $i] : (app_i_o(F, X) <=> app_i_o(G, X))) => (F = G))"},
   {NULL}},
  {"beta redexes are reduced and eta redexes contracted",
   "thf(f_type, type, f: $i > $i). thf(a_type, type, a: $i)."
   "thf(h_type, type, h: ($i > $i) > $o)."
   "thf(ax, axiom, ((^ [X: $i] : (f @ X)) @ a) = a)."
   "thf(g, conjecture, h @ (^ [X: $i] : (f @ X))).",
   {"tff(ax, axiom, (app_i_i(f, a) = a)).\n", "tff(g, conjecture, h(f)).\n"},
   {"lam"}},
  {"a lambda term is lifted over its free variables",
   "thf(f_type, type, f: $i > $i > $i). thf(p_type, type, p: ($i > $i) > $o)."
   "thf(g, conjecture, ! [Y: $i] : (p @ (^ [X: $i] : (f @ X @ Y)))).",
   {"tff(g, conjecture, (! [Y: $i] : p(lam1(Y)))).\n",
    "tff(lam1_def, axiom, (! [Y: $i] : (! [X: $i] : (app_i_i(lam1(Y), X) = f(X, Y))))).\n",
    "lam1: $i > fn_i_i).\n"},
   {"lam2"}},
  {"lambda terms of one shape share their symbol",
   "thf(f_type, type, f: $i > $i > $i). thf(p_type, type, p: ($i > $i) > $o)."
   "thf(a_type, type, a: $i). thf(b_type, type, b: $i)."
   "thf(ax, axiom, ! [Y: $i] : (p @ (^ [X: $i] : (f @ X @ Y))))."
   "thf(g, conjecture, ! [W: $i] : (p @ (^ [Z: $i] : (f @ Z @ W))))."
   "thf(c, axiom, p @ (^ [X: $i] : (f @ X @ a))).",
   {"tff(ax, axiom, (! [Y: $i] : p(lam1(Y)))).\n",
    "tff(g, conjecture, (! [W: $i] : p(lam1(W)))).\n", "tff(c, axiom, p(lam2)).\n"},
   {"lam3"}},
  {"an equation of a constant and a lambda term is read pointwise",
   "thf(s_type, type, s: ($i > $o) > ($i > $o) > $o)."
   "thf(s_ax, axiom, s = (^ [A: $i > $o, B: $i > $o] : ! [X: $i] : ((A @ X) => (B @ X)))).",
   {"tff(s_ax, axiom, (! [X: fn_i_o] : (! [X1: fn_i_o] : (s(X, X1) <=> "
    "(! [X2: $i] : (app_i_o(X, X2) => app_i_o(X1, X2))))))).\n",
    "s: (fn_i_o * fn_i_o) > $o).\n"},
   {"lam"}},
  {"an equation of type $o is an equivalence",
   "thf(p_type, type, p: $o). thf(q_type, type, q: $o)."
   "thf(ax, axiom, p = q). thf(g, conjecture, p != (~ q)).",
   {"tff(ax, axiom, (p <=> q)).\n", "tff(g, conjecture, (~ (p <=> (~ q)))).\n"},
   {NULL}},
  {"connectives and quantifiers as terms",
   "thf(k_type, type, k: ($o > $o) > $o). thf(p_type, type, p: $i > $o). thf(q_type, type, q: $o)."
   "thf(a1, axiom, k @ (~)). thf(a2, axiom, !! @ p). thf(a3, axiom, ?? @ (^ [X: $i] : (p @ X)))."
   "thf(a4, axiom, k @ ((&) @ q)). thf(a5, axiom, (=) @ q @ q).",
   {"tff(a1, axiom, k(lam1)).\n", "tff(a2, axiom, (! [X: $i] : p(X))).\n",
    "tff(a3, axiom, (? [X1: $i] : p(X1))).\n", "tff(a4, axiom, k(lam2)).\n",
    "tff(a5, axiom, (q <=> q)).\n",
    "app_o_o(lam1, X2) <=> (~ X2)"},
   {NULL}},
  {"names keep their quotes",
   "thf('t ype', type, 'my type': $tType). thf(c_type, type, 'C c': 'my type')."
   "thf('the goal', conjecture, 'C c' = 'C c').",
   {"tff('the goal', conjecture, ('C c' = 'C c')).\n", "'my type': $tType).\n",
    "'C c': 'my type').\n"},
   {NULL}},
  {"choice has one fresh function per binder type",
   "thf(s_type, type, s: $tType). thf(c_type, type, thf_choice_0: $i)."
   "thf(g, conjecture, ((@+ [X: $i] : $true) = thf_choice_0) & "
   "((@+ [Y: s] : $true) = (@+ [Z: s] : $true))).",
   {"thf_choice_0_1: fn_i_o > $i).", "thf_choice_2: fn_s_o > s).",
    "tff(thf_choice_0_1_ax,", "tff(thf_choice_2_ax,"},
   {"thf_choice_2_1:"}},
};

typedef struct {
  const char *in;
  const char *why;
} RefuseCase;

static const RefuseCase k_refuse[] = {
  {"thf(id_type, type, id: !> [A: $tType] : (A > A)). thf(goal, conjecture, id = id).", "expected '@' before a type argument"},
  {"thf(list_type, type, list: $tType > $tType). thf(x_type, type, x: list).", "expected '@' before a type constructor argument"},
  {"thf(goal, conjecture, (~ (! [A: $tType] : $true))).", "type quantifiers must form an outer prefix"},
  {"thf(g, conjecture, (@- [X: $i,Y: $i] : $true) = (@- [Z: $i] : $true)).",
   "description binds one variable"},
  {"thf(g, conjecture, (@- [X: $i] : X) = (@- [Z: $i] : $true)).",
   "ill-typed"},
  {"thf(g, conjecture, (@+ [X: $i,Y: $i] : $true) = (@+ [Z: $i] : $true)).",
   "choice binds one variable"},
  {"thf(g, conjecture, (@+ [X: $i] : X) = (@+ [Z: $i] : $true)).",
   "ill-typed"},
  {"thf(f_type, type, f: ($i * $i) > $i).", "product or sum type"},
  {"thf(g, conjecture, (=) = (=)).", "(=) without arguments"},
  {"thf(g, conjecture, !! = !!).", "!! or ?? without an argument"},
  {"thf(g, conjecture, p).", "undeclared symbol p"},
  {"thf(a_type, type, a: $i). thf(g, conjecture, a @ a).", "ill-typed application"},
  {"thf(a_type, type, a: $i). thf(g, conjecture, a & a).", "ill-typed"},
  {"thf(g, conjecture, $less @ 1 @ 2).", "outside TH0"},
  {"thf(p_type, type, p: $i > $o). fof(g, conjecture, p(a)).", "a fof record beside thf records"},
};

static void test_encode(void) {
  for (size_t i = 0; i < sizeof k_encode / sizeof k_encode[0]; i++) {
    const EncodeCase *c = &k_encode[i];
    char why[512];
    char *out = encode(c->in, why, sizeof why);
    if (out == NULL) {
      check(0, c->name, why);
      continue;
    }
    for (int j = 0; j < 6 && c->has[j] != NULL; j++) {
      char what[8192];
      snprintf(what, sizeof what, "missing \"%s\" in:\n%s", c->has[j], out);
      check(strstr(out, c->has[j]) != NULL, c->name, what);
    }
    for (int j = 0; j < 4 && c->lacks[j] != NULL; j++) {
      char what[8192];
      snprintf(what, sizeof what, "unwanted \"%s\" in:\n%s", c->lacks[j], out);
      check(strstr(out, c->lacks[j]) == NULL, c->name, what);
    }
    free(out);
  }
  for (size_t i = 0; i < sizeof k_refuse / sizeof k_refuse[0]; i++) {
    const RefuseCase *c = &k_refuse[i];
    char why[512];
    char *out = encode(c->in, why, sizeof why);
    char what[8192];
    snprintf(what, sizeof what, "want a give-up naming \"%s\", got %s%s", c->why,
             (out != NULL) ? "the text:\n" : "", (out != NULL) ? out : why);
    check(out == NULL && strstr(why, c->why) != NULL, c->in, what);
    free(out);
  }
}

// The comprehension constants, with THVM_ATP_THF_COMPREHENSION set.
static void test_comprehension(void) {
  static const char *const k_has[] = {
    "tff(k_i_o_def, axiom, (! [Y: $o] : (! [X: $i] : (app_i_o(k_i_o(Y), X) <=> Y)))).\n",
    "tff(not_i_o_def, axiom, (! [P1: fn_i_o] : (! [X: $i] : (app_i_o(not_i_o(P1), X) <=> "
    "(~ app_i_o(P1, X)))))).\n",
    "and_i_o: (fn_i_o * fn_i_o) > fn_i_o).\n",
    "tff(eq_i_o_def, axiom, (! [Y1: $i] : (! [X: $i] : (app_i_o(eq_i_o(Y1), X) <=> (X = Y1))))).\n",
  };
  setenv("THVM_ATP_THF_COMPREHENSION", "1", 1);
  char why[512];
  char *out = encode("thf(p_type, type, p: $i > $o). thf(g, conjecture, ? [P: $i > $o] : (P = p)).",
                     why, sizeof why);
  unsetenv("THVM_ATP_THF_COMPREHENSION");
  if (out == NULL) {
    check(0, "comprehension", why);
    return;
  }
  for (size_t i = 0; i < sizeof k_has / sizeof k_has[0]; i++) {
    char what[8192];
    snprintf(what, sizeof what, "missing \"%s\" in:\n%s", k_has[i], out);
    check(strstr(out, k_has[i]) != NULL, "comprehension", what);
  }
  int noted = 0;
  for (int j = 0; j < g_th_nnote; j++) {
    noted |= strcmp(g_th_note_rec[j], "k_i_o_def") == 0 &&
             strcmp(g_th_note_src[j], "introduced(definition, [new_symbols(definition, [k_i_o])])") == 0;
  }
  check(noted, "comprehension", "k_i_o_def is not cited as introduced(definition, ...)");
  free(out);
}

// The higher-order Skolemization and the partial applications, with
// THVM_ATP_THF_PARTIAL set: an existential the clausal form Skolemizes (in
// an axiom, or under a negative position of the conjecture) becomes a
// Skolem function applied to the variables of its scope, one of negative
// polarity in an axiom stays, and each constant whose partial application
// has a variable's type gets a symbol for it.
static void test_partial(void) {
  static const char *const k_has[] = {
    "tff(ax, axiom, (! [X: $i] : r(X, thf_sk_1(X)))).\n",
    "(? [Y: $i] : r(Y, X",
    "tff(g, conjecture, ((! [X2: $i] : (p(thf_sk_2(X2)) & r(thf_sk_2(X2), X2))) => ",
    "tff(thf_sk_1_pa0_def, axiom, (! [X",
    "(app_i_i(thf_sk_1_pa0, X",
    "r_pa1: $i > fn_i_o).\n",
    "tff(p_pa0_def, axiom, (! [X",
  };
  static const char *const k_lacks[] = {"thf_sk_3"};
  setenv("THVM_ATP_THF_PARTIAL", "1", 1);
  char why[512];
  char *out = encode("thf(r_type, type, r: $i > $i > $o). thf(p_type, type, p: $i > $o)."
                     "thf(ax, axiom, ! [X: $i] : ? [Y: $i] : (r @ X @ Y))."
                     "thf(neg, axiom, ! [X: $i] : ((? [Y: $i] : (r @ Y @ X)) => (p @ X)))."
                     "thf(g, conjecture, (! [X: $i] : ? [Y: $i] : ((p @ Y) & (r @ Y @ X))) => "
                     "? [F: $i > $i, P: $i > $o] : ! [X: $i] : ((r @ X @ (F @ X)) & (P @ X))).",
                     why, sizeof why);
  unsetenv("THVM_ATP_THF_PARTIAL");
  if (out == NULL) {
    check(0, "partial", why);
    return;
  }
  for (size_t i = 0; i < sizeof k_has / sizeof k_has[0]; i++) {
    char what[8192];
    snprintf(what, sizeof what, "missing \"%s\" in:\n%s", k_has[i], out);
    check(strstr(out, k_has[i]) != NULL, "partial", what);
  }
  for (size_t i = 0; i < sizeof k_lacks / sizeof k_lacks[0]; i++) {
    char what[8192];
    snprintf(what, sizeof what, "unwanted \"%s\" in:\n%s", k_lacks[i], out);
    check(strstr(out, k_lacks[i]) == NULL, "partial", what);
  }
  free(out);
  out = encode("thf(r_type, type, r: $i > $i > $o). thf(p_type, type, p: $i > $o)."
               "thf(ax, axiom, ! [X: $i] : ? [Y: $i] : (r @ X @ Y))."
               "thf(g, conjecture, ? [P: $i > $o] : ! [X: $i] : (P @ X)).", why, sizeof why);
  if (out == NULL) {
    check(0, "partial off", why);
    return;
  }
  char what[8192];
  snprintf(what, sizeof what, "Skolemized or partial without THVM_ATP_THF_PARTIAL:\n%s", out);
  check(strstr(out, "thf_sk_") == NULL && strstr(out, "_pa0") == NULL, "partial off", what);
  free(out);
}

// The abstractions of the conjecture's formulas (THVM_ATP_THF_ABSTRACTIONS):
// the disjunction of the conclusion, abstracted over X and Y in both
// orders, its atom r @ X @ Y not (that is r), and nothing without the
// option; an atom abstracted over one of its variables.
static void test_abstractions(void) {
  static const char *const k_in =
      "thf(r_type, type, r: $i > $i > $o)."
      "thf(g, conjecture, ! [X: $i, Y: $i] : ((! [P: $i > $i > $o] : "
      "(((! [U: $i, V: $i] : ((r @ U @ V) => (P @ U @ V))) & (! [U: $i] : (P @ U @ U))) "
      "=> (P @ X @ Y))) => ((r @ X @ Y) | (X = Y)))).";
  static const char *const k_has[] = {
      ", X), Y) <=> (r(X, Y) | (X = Y)))))).",
      ", Y), X) <=> (r(X, Y) | (X = Y)))))).",
      ", U), V) <=> (r(U, V) => app_i_o(app_i_i_o(P, U), V)))))))."};
  setenv("THVM_ATP_THF_ABSTRACTIONS", "1", 1);
  char why[512];
  char *out = encode(k_in, why, sizeof why);
  unsetenv("THVM_ATP_THF_ABSTRACTIONS");
  if (out == NULL) {
    check(0, "abstractions", why);
    return;
  }
  for (size_t i = 0; i < sizeof k_has / sizeof k_has[0]; i++) {
    char what[8192];
    snprintf(what, sizeof what, "missing \"%s\" in:\n%.6000s", k_has[i], out);
    check(strstr(out, k_has[i]) != NULL, "abstractions", what);
  }
  char eta[8192];
  snprintf(eta, sizeof eta, "the atom r @ U @ V abstracted over U and V in:\n%.6000s", out);
  check(strstr(out, "U), V) <=> r(U, V))") == NULL, "abstractions eta", eta);
  free(out);
  static const char *const k_ind =
      "thf(q_type, type, q: $i > $o). thf(f_type, type, f: $i > $i > $i)."
      "thf(ind, axiom, ! [P: $i > $o, Y: $i] : ((P @ Y) => (P @ (f @ Y @ Y))))."
      "thf(g, conjecture, ! [X: $i, N: $i] : (q @ (f @ X @ N))).";
  setenv("THVM_ATP_THF_ABSTRACTIONS", "1", 1);
  out = encode(k_ind, why, sizeof why);
  unsetenv("THVM_ATP_THF_ABSTRACTIONS");
  if (out == NULL) {
    check(0, "abstractions of an atom", why);
    return;
  }
  char atom[8192];
  snprintf(atom, sizeof atom, "missing the atom abstracted over N in:\n%.6000s", out);
  check(strstr(out, "(X), N) <=> q(f(X, N)))))).") != NULL, "abstractions of an atom", atom);
  free(out);
  out = encode(k_in, why, sizeof why);
  if (out == NULL) {
    check(0, "abstractions off", why);
    return;
  }
  char what[8192];
  snprintf(what, sizeof what, "abstractions without THVM_ATP_THF_ABSTRACTIONS:\n%s", out);
  check(strstr(out, "abs1") == NULL, "abstractions off", what);
  free(out);
}

// A lifted lambda term that is an instance of another gets the equation
// between their symbols; one that is only by capturing a bound variable, or
// only by identifying free variables, gets none.
static void test_lam_instances(void) {
  static const char *const k_types =
      "thf(nat_type, type, nat: $tType). thf(c_type, type, c: nat)."
      "thf(times_type, type, times: nat > nat > nat). thf(s_type, type, s: nat > nat)."
      "thf(sum_type, type, sum: (nat > nat) > nat). thf(p_type, type, p: nat > nat).";
  static const char *const k_cases[][3] = {
      {"thf(ax, axiom, ! [F: nat > nat] : ((sum @ ^ [X: nat] : (times @ (F @ X) @ X)) = c)).",
       "thf(g, conjecture, (sum @ ^ [X: nat] : (times @ (p @ X) @ X)) = c).",
       "tff(lam2_lam1, axiom, (lam2 = lam1(p)))."},
      {"thf(ax, axiom, ! [F: nat] : ((sum @ ^ [X: nat] : (times @ F @ (s @ X))) = c)).",
       "thf(g, conjecture, (sum @ ^ [X: nat] : (times @ (p @ X) @ (s @ X))) = c).", NULL},
      {"thf(ax, axiom, ! [A: nat, B: nat] : ((sum @ ^ [X: nat] : (times @ A @ (times @ B @ X))) = c)).",
       "thf(g, conjecture, ! [Y: nat] : ((sum @ ^ [X: nat] : (times @ Y @ (times @ Y @ X))) = c)).",
       NULL}};
  for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; i++) {
    char in[1024];
    snprintf(in, sizeof in, "%s%s%s", k_types, k_cases[i][0], k_cases[i][1]);
    char why[512];
    char *out = encode(in, why, sizeof why);
    if (out == NULL) {
      check(0, "lambda instances", why);
      continue;
    }
    char what[8192];
    if (k_cases[i][2] != NULL) {
      snprintf(what, sizeof what, "missing \"%s\" in:\n%.6000s", k_cases[i][2], out);
      check(strstr(out, k_cases[i][2]) != NULL, "lambda instances", what);
    } else {
      snprintf(what, sizeof what, "an equation by capture in:\n%.6000s", out);
      check(strstr(out, "_lam") == NULL, "lambda instances", what);
    }
    free(out);
  }
}

// A definition is unfolded into the records that use it and dropped, and each
// changed record cites it.
static void test_unfold(void) {
  char why[512];
  char *out = encode("thf(s_type, type, s: ($i > $o) > ($i > $o) > $o)."
                     "thf(s_def, definition, s = (^ [A: $i > $o, B: $i > $o] : "
                     "! [X: $i] : ((A @ X) => (B @ X))))."
                     "thf(t_type, type, t: ($i > $o) > $o)."
                     "thf(t_def, definition, t = (^ [A: $i > $o] : (s @ A @ A)))."
                     "thf(g, conjecture, ? [P: $i > $o] : (t @ P)).",
                     why, sizeof why);
  if (out == NULL) {
    check(0, "unfold", why);
    return;
  }
  char what[8192];
  snprintf(what, sizeof what, "not unfolded:\n%s", out);
  check(strstr(out, "tff(g, conjecture, (? [P: fn_i_o] : (! [X") != NULL &&
            strstr(out, "(app_i_o(P, X") != NULL,
        "unfold", what);
  check(strstr(out, "s_def") == NULL && strstr(out, "t_def") == NULL && strstr(out, "s:") == NULL &&
            strstr(out, "t:") == NULL,
        "unfold", what);
  int noted = 0;
  for (int j = 0; j < g_th_nnote; j++) {
    noted |= strcmp(g_th_note_rec[j], "g") == 0 &&
             strstr(g_th_note_src[j], ", g), [definition_unfolding([t_def, s_def])]") != NULL;
  }
  check(noted, "unfold", "g does not cite definition_unfolding([t_def, s_def])");
  free(out);
}

// Definitions whose unfolding doubles at each level, past the node cap: the
// encoding keeps them as axioms instead of giving up.
static void test_unfold_too_large(void) {
  static char in[16384];
  size_t n = (size_t)snprintf(in, sizeof in,
                              "thf(f_type, type, f: $i > $i). thf(a_type, type, a: $i)."
                              "thf(d0_type, type, d0: $i > $i)."
                              "thf(d0_def, definition, d0 = (^ [X: $i] : (f @ (f @ X)))).");
  for (int k = 1; k <= 24; k++) {
    n += (size_t)snprintf(in + n, sizeof in - n,
                          "thf(d%d_type, type, d%d: $i > $i)."
                          "thf(d%d_def, definition, d%d = (^ [X: $i] : (d%d @ (d%d @ X)))).",
                          k, k, k, k, k - 1, k - 1);
  }
  snprintf(in + n, sizeof in - n, "thf(g, conjecture, (d24 @ a) = (d24 @ a)).");
  char why[512];
  char *out = encode(in, why, sizeof why);
  if (out == NULL) {
    check(0, "unfold too large", why);
    return;
  }
  char what[8192];
  snprintf(what, sizeof what, "definitions not kept:\n%.4000s", out);
  check(strstr(out, "tff(g, conjecture, (d24(a) = d24(a))).\n") != NULL &&
            strstr(out, "tff(d24_def, definition, (! [X24: $i] : (d24(X24) = d23(d23(X24))))).\n") != NULL,
        "unfold too large", what);
  free(out);
}

static char g_run_out[32768];

// FindProof's SZS status for path (a direct run in a forked child, its
// standard output in g_run_out), or "" when it prints none.
// The flags of the sup-vamp and thf-partial lanes (main.c SCHEDULE), and
// sup-vamp with the abstractions: a lane re-executes FindProof, which this
// test cannot, so a case passes the lane's flags instead.
#define SUP_VAMP    "--fof-sup=1 --fof-sup-only=vamp"
#define THF_PARTIAL SUP_VAMP " --thf-partial=1"
#define THF_ABS     SUP_VAMP " --thf-abstractions=1"

static void run_status(const char *path, int wall, int proof, const char *comp,
                       const char *flags, char *status, size_t cap) {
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
    if (comp != NULL) {
      setenv("THVM_ATP_THF_COMPREHENSION", comp, 1);
    } else {
      unsetenv("THVM_ATP_THF_COMPREHENSION");
    }
    unsetenv("THVM_ATP_THF_PARTIAL");
    setenv("THVM_TPTP_HOL", "0", 1);  // the encoding alone
    char wallarg[32];
    snprintf(wallarg, sizeof wallarg, "--wall=%d", wall);
    char flagbuf[256];
    char *argv[16] = {(char *)"FindProof", (char *)"--szs", wallarg};
    int argc = 3;
    if (flags != NULL) {
      snprintf(flagbuf, sizeof flagbuf, "%s", flags);
      for (char *tok = strtok(flagbuf, " "); tok != NULL && argc < 12; tok = strtok(NULL, " ")) {
        argv[argc++] = tok;
      }
    }
    if (proof) {
      argv[argc++] = (char *)"--proof";
    }
    argv[argc++] = (char *)path;
    int rc = findproof_main(argc, argv);
    fflush(stdout);
    _exit(rc);
  }
  close(fd[1]);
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
    memcpy(g_run_out + n, sink, keep);
    n += keep;
  }
  g_run_out[n] = '\0';
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
  const char *s = strstr(g_run_out, "SZS status ");
  if (s != NULL) {
    s += strlen("SZS status ");
    size_t l = strcspn(s, " \n");
    snprintf(status, cap, "%.*s", (int)l, s);
  }
}

typedef struct {
  const char *file;     // under tests/atp/data/thf/
  const char *want;     // NULL: neither Theorem nor a model claim
  const char *comp;     // THVM_ATP_THF_COMPREHENSION, or NULL for unset
  const char *flags;    // FindProof flags, or NULL for the default run
} RunCase;

static const RunCase k_runs[] = {
  {"apply_var.p", "Theorem", NULL, NULL},
  {"lambda_lift.p", "Theorem", NULL, NULL},
  {"funext.p", "Theorem", NULL, NULL},
  {"definition.p", "Theorem", NULL, NULL},
  {"bool_term.p", "Theorem", NULL, NULL},
  {"conn_term.p", "Theorem", NULL, NULL},
  {"bools_differ.p", NULL, NULL, NULL},
  {"lift_free_var.p", NULL, NULL, NULL},
  {"choice.p", "Theorem", NULL, NULL},
  {"choice_empty.p", NULL, NULL, NULL},
  {"description.p", "Theorem", NULL, NULL},
  {"description_multiple.p", NULL, NULL, NULL},
  {"poly_description.p", "Theorem", NULL, NULL},
  {"poly_th1.p", "Theorem", NULL, NULL},
  {"poly_constructor.p", "Theorem", NULL, NULL},
  {"poly_general_false.p", NULL, NULL, NULL},
  {"poly_axioms.p", "Unsatisfiable", NULL, NULL},
  {"comp_k.p", "GaveUp", "0", NULL},
  {"comp_k.p", "Theorem", "1", NULL},
  {"comp_leibniz.p", "Theorem", "1", NULL},
  {"bools_differ.p", NULL, "1", NULL},
  {"lift_free_var.p", NULL, "1", NULL},
  {"ho_skolem.p", "GaveUp", NULL, SUP_VAMP},
  {"ho_skolem.p", "Theorem", NULL, THF_PARTIAL},
  {"ho_skolem_false.p", NULL, NULL, THF_PARTIAL},
  {"partial_app.p", "GaveUp", NULL, SUP_VAMP},
  {"partial_app.p", "Theorem", NULL, THF_PARTIAL},
  {"partial_false.p", NULL, NULL, THF_PARTIAL},
  {"bools_differ.p", NULL, NULL, THF_PARTIAL},
  {"lift_free_var.p", NULL, NULL, THF_PARTIAL},
  {"choice_empty.p", NULL, NULL, THF_PARTIAL},
  {"poly_general_false.p", NULL, NULL, THF_PARTIAL},
  {"abs_closure.p", "GaveUp", NULL, SUP_VAMP},
  {"abs_closure.p", "Theorem", NULL, THF_ABS},
  {"abs_closure_false.p", NULL, "1", THF_ABS},
  {"abs_induction.p", "GaveUp", NULL, SUP_VAMP},
  {"abs_induction.p", "Theorem", NULL, THF_ABS},
  {"abs_induction_false.p", NULL, NULL, THF_ABS},
  {"lam_instance.p", "Theorem", NULL, SUP_VAMP},
  {"lam_instance_false.p", NULL, NULL, SUP_VAMP},
  {"bools_differ.p", NULL, "1", THF_ABS},
  {"lift_free_var.p", NULL, "1", THF_ABS},
  {"choice_empty.p", NULL, "1", THF_ABS},
  {"poly_general_false.p", NULL, "1", THF_ABS},
};

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/thf/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void test_runs(void) {
  for (size_t i = 0; i < sizeof k_runs / sizeof k_runs[0]; i++) {
    const RunCase *c = &k_runs[i];
    char path[1024];
    data_path(c->file, path, sizeof path);
    char status[64];
    run_status(path, 20, 0, c->comp, c->flags, status, sizeof status);
    printf("  %-20s %-4s %-48s %s\n", c->file, c->comp != NULL ? c->comp : "-",
           c->flags != NULL ? c->flags : "-", status[0] != '\0' ? status : "(no status)");
    char what[200];
    if (c->want != NULL) {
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

// A proof of a THF problem cites the input's records by their names, a
// lifted lambda term as a definition and extensionality as a theory axiom.
static void test_proof_leaves(void) {
  static const struct {
    const char *file;
    const char *want[2];
    const char *flags;
  } k_leaves[] = {
    {"lambda_lift.p", {"lambda_lift.p', at_c_def)).",
                       "introduced(definition, [new_symbols(definition, [lam1])]))."}, NULL},
    {"funext.p", {"funext.p', f_is_g)).", "introduced(theory_axiom, []))."}, NULL},
    {"definition.p",
     {"definition.p', goal), [definition_unfolding([subset_def]), new_symbols(skolem, [thf_csk_1, thf_csk_2, thf_csk_3])]).", NULL},
     NULL},
    {"choice.p", {"choice.p', p_a)).", "introduced(axiom_of_choice, [new_symbols(axiom_of_choice, ["}, NULL},
    {"description.p", {"description.p', unique)).", "introduced(axiom_of_choice, [new_symbols(axiom_of_choice, [thf_description_"}, NULL},
    {"ho_skolem.p", {"ho_skolem.p', goal), [new_symbols(skolem, [thf_sk_1])]).",
                     "introduced(definition, [new_symbols(definition, [thf_sk_1_pa0])]))."}, THF_PARTIAL},
  };
  for (size_t i = 0; i < sizeof k_leaves / sizeof k_leaves[0]; i++) {
    char path[1024];
    data_path(k_leaves[i].file, path, sizeof path);
    char status[64];
    run_status(path, 20, 1, NULL, k_leaves[i].flags, status, sizeof status);
    for (int j = 0; j < 2 && k_leaves[i].want[j] != NULL; j++) {
      char what[33000];
      snprintf(what, sizeof what, "no leaf ending \"%s\" (status %s):\n%s", k_leaves[i].want[j],
               status, g_run_out);
      check(strcmp(status, "Theorem") == 0 && strstr(g_run_out, k_leaves[i].want[j]) != NULL,
            k_leaves[i].file, what);
    }
  }
}

// Compare both evaluators with a direct calculation over explicit
// finite sets. Vary every predicate, endofunction and binary relation
// on two elements, then exercise the non-binary table representation.
static void test_thf_models(void) {
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    check(0, "finite THF", g_i10_msg);
    th_reset();
    return;
  }
  ThModel *m = i10_alloc(sizeof *m);
  const char *problem =
    "thf(f,type,f:$i>$i). thf(p,type,p:$i>$o). thf(r,type,r:$i>$i>$o)."
    "thf(a,axiom,! [X:$i] : ((p @ X) => (r @ X @ (f @ X))))."
    "thf(b,axiom,? [X:$i] : ! [Y:$i] : ((r @ Y @ X) <=> (p @ Y)))."
    "thf(c,axiom,(p = (^ [X:$i] : (p @ (f @ X)))))."
    "thf(d,axiom,? [F:$i>$i] : ! [X:$i] : ((f @ (F @ X)) = X))."
    "thf(e,axiom,! [Q:$i>$o] : ! [Y:$i] : (((p @ Y) & (Q @ Y)) => (Q @ (f @ Y)))).";
  int ok = thm_read(m, problem);
  check(ok && m->nax == 5 && g_th_consts.n == 3, "finite THF", "input");
  if (!ok || m->nax != 5 || g_th_consts.n != 3) {
    th_reset();
    return;
  }
  for (u32 n = 2; n <= 3; n++) {
    check(thm_sizes(m, &n), "finite THF", "sizes");
    u32 nr = n == 2 ? 16u : 4u;
    u32 nf = n == 2 ? 4u : 27u;
    for (u32 j = 0; j < nr; j++) {
      u32 r = n == 2 ? j : j * 153u;
      for (u32 p = 0; p < (1u << n); p++) {
        for (u32 f = 0; f < nf; f++) {
          u32 fx[3], image = 0u, u = f;
          for (u32 x = 0; x < n; x++) {
            fx[x] = u % n;
            u /= n;
            image |= 1u << fx[x];
          }
          u32 truth[] = {1u, 0u, 1u, image + 1u == (1u << n), 1u};
          for (u32 x = 0; x < n; x++) {
            u32 px = (p >> x) & 1u;
            truth[0] &= !px || ((r >> (n * x + fx[x])) & 1u);
            u32 column = 0u;
            for (u32 y = 0; y < n; y++) {
              column |= ((r >> (n * y + x)) & 1u) << y;
            }
            truth[1] |= column == p;
            truth[2] &= px == ((p >> fx[x]) & 1u);
            truth[4] &= !px || fx[x] == x;
          }
          m->value[0] = f;
          m->value[1] = p;
          m->value[2] = r;
          m->fuel = THM_WORK;
          for (int k = 0; k < m->nax; k++) {
            check(thm_eval(m, m->axiom[k], NULL, NULL, 0) == truth[k], "finite THF", "closure evaluator");
            check(thm_eval_table(m, m->axiom[k], NULL, 0) == truth[k], "finite THF", "table evaluator");
          }
        }
      }
      ThwText out = {.data = i10_alloc(THW_PROOF)};
      thm_map(&out, m, g_th_consts.v[2]);
      for (u32 x = 0; x < n; x++) {
        for (u32 y = 0; y < n; y++) {
          const char *bit = ((r >> (n * x + y)) & 1u) ? "$true" : "$false";
          const char *pair = i10_fmt("((r @ thfm_fmb_0_%u) @ thfm_fmb_0_%u) = %s", x, y, bit);
          check(strstr(out.data, pair) != NULL, "finite THF", "relation argument order");
        }
      }
    }
  }
  th_reset();
}

// bin/test_atp_thf --encode problem.p prints the problem's TF0 encoding (its
// includes spliced) instead of testing.
static int print_encoded(const char *path) {
  char *raw = tp_read_file(path, NULL);
  if (raw == NULL) {
    fprintf(stderr, "cannot read %s\n", path);
    return 2;
  }
  char why[512];
  g_cli_probpath = path;
  char *out = encode(tp_preprocess(path, raw), why, sizeof why);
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
  if (argc == 3 && strcmp(argv[1], "--encode") == 0) {
    return print_encoded(argv[2]);
  }
  test_encode();
  test_comprehension();
  test_partial();
  test_abstractions();
  test_lam_instances();
  test_unfold();
  test_unfold_too_large();
  test_runs();
  test_proof_leaves();
  test_thf_models();
  printf("test_atp_thf: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
