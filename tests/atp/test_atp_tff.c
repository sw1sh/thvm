// Typed first-order input (tools/atp_cli/tff_erase.c over the tff reader in
// tools/atp_cli/ifeq10.c): which sorts the TF0 to FOF translation tags, the
// tag axioms, the fixed-point guards on binders that can be existential, the
// refusals outside TF0, and FindProof's SZS status on the problems of
// tests/atp/data/tff/ (direct runs, each in a forked child).  The soundness
// case is card_counter.p: plain erasure proves its false conjecture, so a
// Theorem there fails the test.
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
  const char *lacks[3];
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
    "fof(c5, axiom, (~ ($true) | $false)).\n"},
   {NULL}},
};

typedef struct {
  const char *in;
  const char *why;
} RefuseCase;

static const RefuseCase k_refuse[] = {
  {"tff(f_decl, type, f: $int > $int).", "arithmetic sort $int is outside TF0"},
  {"tff(c_decl, type, c: $real).", "arithmetic sort $real is outside TF0"},
  {"tff(c_decl, type, c: $i). tff(ax, axiom, c = 1).", "number 1: arithmetic is outside TF0"},
  {"tff(ax, axiom, ![X]: f(X) = $sum(X, X)).", "$sum: arithmetic and FOOL are outside TF0"},
  {"tff(ax, axiom, $less(a, b)).", "$less: arithmetic and FOOL are outside TF0"},
  {"tff(ax, axiom, ![X]: f(X) = $ite(p(X), a, b)).", "$ite: arithmetic and FOOL are outside TF0"},
  {"tff(list_type, type, list: $tType > $tType).", "a type constructor (TF1) is outside TF0"},
  {"tff(nil_decl, type, nil: !>[A: $tType]: list(A)).", "a polymorphic type (!>): TF1 is outside TF0"},
  {"tff(c_decl, type, c: list(a)).", "type constructor list with arguments: TF1 is outside TF0"},
  {"tff(ax, axiom, !>[A: $tType]: p).", "polymorphic quantification (!>): TF1 is outside TF0"},
  {"tff(ax, axiom, ![A: $tType]: p).", "a type variable: TF1 is outside TF0"},
  {"tff(c_decl, type, c: A).", "type variable A: TF1 is outside TF0"},
  {"tff(p_decl, type, p: $o > $o).", "a $o argument (FOOL) is outside TF0"},
  {"tff(ax, axiom, ![P: $o]: P).", "a $o variable: FOOL is outside TF0"},
  {"tff(p_decl, type, p: $i > $o). tff(ax, axiom, ![X]: f(p(X)) = X).",
   "predicate p is used as a term: FOOL is outside TF0"},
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
    for (int j = 0; j < 3 && c->lacks[j] != NULL; j++) {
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

// FindProof's SZS status for path (a direct run in a forked child, its
// standard output in g_run_out), or "" when it prints none.
static void run_status(const char *path, int wall, int proof, char *status, size_t cap) {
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
    char *argv[] = {(char *)"FindProof", (char *)"--szs", wallarg, (char *)path, NULL, NULL};
    if (proof) {
      argv[4] = argv[3];
      argv[3] = (char *)"--proof";
    }
    int rc = findproof_main(proof ? 5 : 4, argv);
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
  const char *file;
  const char *want;   // NULL: any status but Theorem
} RunCase;

static const RunCase k_runs[] = {
  {"two_sorts_theorem.p", "Theorem"},
  {"card_theorem.p", "Theorem"},
  {"exists_fixed_point.p", "Theorem"},
  {"monotonic_ueq.p", "Theorem"},
  {"list_append.p", "Theorem"},
  {"agatha.p", "Theorem"},
  {"card_counter.p", NULL},
  {"arith_int.p", "GaveUp"},
  {"poly_tf1.p", "GaveUp"},
};

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/tff/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void test_runs(void) {
  for (size_t i = 0; i < sizeof k_runs / sizeof k_runs[0]; i++) {
    const RunCase *c = &k_runs[i];
    char path[1024];
    data_path(c->file, path, sizeof path);
    char status[64];
    run_status(path, 20, 0, status, sizeof status);
    printf("  %-22s %s\n", c->file, status[0] != '\0' ? status : "(no status)");
    char what[200];
    if (c->want != NULL) {
      snprintf(what, sizeof what, "status %s, want %s", status, c->want);
      check(strcmp(status, c->want) == 0, c->file, what);
    } else {
      snprintf(what, sizeof what, "status %s: the conjecture is false", status);
      check(status[0] != '\0' && strcmp(status, "Theorem") != 0, c->file, what);
    }
  }
}

// A proof of a TF0 problem cites the input's records by their names, and
// the tag axioms as introduced.
static void test_proof_leaves(void) {
  char path[1024];
  data_path("card_theorem.p", path, sizeof path);
  char status[64];
  run_status(path, 20, 1, status, sizeof status);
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

int main(void) {
  test_erase();
  test_runs();
  test_proof_leaves();
  printf("test_atp_tff: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
