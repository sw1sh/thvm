// test_atp_epr.c - Inst-Gen and grounding to SAT on effectively
// propositional input (src/fol/instgen.c, tools/atp_cli/epr.c).
//
// The engine directly: Inst-Gen alone (no grounding budget) refutes a
// non-Horn set and one that needs the equality axioms (added once S
// saturates without them), with an unsatisfiable core of instances; it
// saturates a satisfiable set without claiming a Herbrand model, which
// the full grounding gives; the full grounding instantiates a clause only
// at the facts of its fact-predicate literals and over the constants of its
// variables' inferred sorts, and repairs a model that breaks equality with
// the ground axiom instance it violates; a pigeonhole set past the plain
// solver's conflicts is refuted by the preprocessed one, its core without a
// clause beside it; a function term and a poll that stops at once leave it
// undecided.
//
// FindProof as the schedule's epr lane (THVM_ATP_EPR_SLICE=2, what
// --epr-slice=2 sets), by full grounding and by Inst-Gen alone
// (THVM_ATP_EPR_GROUND=0): a theorem and an unsatisfiable CNF set come
// with proofs CheckProof verifies, and so does a chain over facts (one
// whose core is too large for one checked step closes through
// conjunctions of its clauses); a
// countersatisfiable conjecture and a set satisfiable only with two
// constants equal are claimed only from the full grounding, once the
// model makes every formula true, an atom outside the sort of its place
// read at one of the sort's constants; a distinct object refuses the claim; a
// function term makes the lane give up.
//
// Each run is a FindProof run in a forked child over the FindProof
// translation unit with its main renamed (FINDPROOF_LIB).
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

// --- the engine ---------------------------------------------------------------

#define LAB_P 200u
#define LAB_Q 201u
#define LAB_R 202u
#define LAB_S 203u
#define LAB_A 300u
#define LAB_B 301u
#define LAB_F 302u
#define LAB_N 303u
#define LAB_C 304u

static Term t_c(u32 lab) {
  return term_new_ctr(lab, NULL, 0u);
}

static Term t_v(u32 id) {
  return term_new_fvr(id);
}

static Term t_a1(u32 lab, Term x) {
  return term_new_ctr(lab, &x, 1u);
}

static Term t_a2(u32 lab, Term x, Term y) {
  Term k[2] = { x, y };
  return term_new_ctr(lab, k, 2u);
}

// A clause of n literals: atoms at[i], negated where neg[i].
static FolClause *cl_new(u32 n, const Term *at, const u8 *neg) {
  FolClause *c = fol_clause_new(n);
  for (u32 i = 0; i < n; i++) {
    c->lits[i].atom = at[i];
    c->lits[i].sign = neg[i];
  }
  return c;
}

static FolIgOpts opts(double ground) {
  FolIgOpts o;
  memset(&o, 0, sizeof o);
  o.lab_true    = PC_LAB_TRUE;
  o.lab_false   = PC_LAB_FALSE;
  o.ground_lits = ground;
  o.lit_budget  = 1e6;
  return o;
}

static int stop_now(void *arg) {
  (void)arg;
  return 1;
}

// Every core member is an instance of its template's clause: its ground
// arguments agree with the template's constants.
static int core_instances(const FolIg *g) {
  for (u32 k = 0; k < g->ncore; k++) {
    const IgCl   *cl = &g->cl[g->core[k]];
    const IgTmpl *tm = &g->tm[cl->t];
    const u32    *ta = g->ta + tm->arg;
    const u32    *ca = g->arg + cl->arg;
    for (u32 j = 0; j < tm->nargs; j++) {
      if (!(ta[j] & IG_VAR) && ta[j] != ca[j]) {
        return 0;
      }
    }
  }
  return g->ncore > 0u;
}

static u32 instances_of(const FolIg *g, u32 t) {
  u32 n = 0u;
  for (u32 k = 0; g != NULL && k < g->ncl; k++) {
    n += g->cl[k].t == t;
  }
  return n;
}

// p(X) | q(Y) | r(Z), ~p(a), ~q(b), ~r(c), and what equality adds to it.
static void test_ranges(void) {
  Term X = t_v(0), Y = t_v(1), Z = t_v(2);
  Term a = t_c(LAB_A), b = t_c(LAB_B), c = t_c(LAB_C);
  u8 pos[3] = { 0, 0, 0 }, neg[2] = { 1, 1 };
  Term w[3]  = { t_a1(LAB_P, X), t_a1(LAB_Q, Y), t_a1(LAB_S, Z) };
  Term na[1] = { t_a1(LAB_P, a) }, nb[1] = { t_a1(LAB_Q, b) }, nc[1] = { t_a1(LAB_S, c) };
  FolClause *s[5] = { cl_new(3, w, pos), cl_new(1, na, neg), cl_new(1, nb, neg), cl_new(1, nc, neg), NULL };
  FolIgOpts o = opts(10.0);
  FolIg *g = fol_instgen(s, 4, &o);
  check(g != NULL && g->full && g->status == FOL_IG_UNSAT && g->ncl == 4u && core_instances(g), "ranges",
        "a variable takes the constants of its places alone");
  printf("  three sorts: status %d, %u clause(s)\n", g ? g->status : -1, g ? g->ncl : 0u);
  fol_ig_free(g);

  // a = d: d is of the sort of a.
  FolIgOpts full = opts(1e6);
  Term ad[1] = { t_a2(FOL_LAB_EQ, a, t_c(LAB_C + 1u)) };
  s[4] = cl_new(1, ad, pos);
  g = fol_instgen(s, 5, &full);
  check(g != NULL && g->full && g->status == FOL_IG_UNSAT && instances_of(g, 0u) == 2u, "ranges_eq",
        "an equation gives its sides one sort");
  fol_ig_free(g);

  // X != Y | p(X) gives p and q no common sort, X = Y | p(X) the whole domain.
  Term ne[3] = { t_a2(FOL_LAB_EQ, X, Y), t_a1(LAB_P, X), t_a1(LAB_P, Y) };
  u8 npp[3] = { 1, 0, 0 };
  s[4] = cl_new(3, ne, npp);
  g = fol_instgen(s, 5, &full);
  check(g != NULL && g->full && g->nsort != 0u && instances_of(g, 0u) == 1u, "ranges_ne",
        "a disequation leaves the sorts apart");
  fol_ig_free(g);
  s[4] = cl_new(3, ne, pos);
  g = fol_instgen(s, 5, &full);
  check(g != NULL && g->full && g->nsort == 0u && instances_of(g, 0u) == 27u, "ranges_bound",
        "an equation of variables needs every instance");
  fol_ig_free(g);
}

// Nine pigeons, eight holes, and a clause of a tenth pigeon no refutation uses.
static void test_pigeons(void) {
  enum { HOLES = 8, BIRDS = HOLES + 1, N = BIRDS + BIRDS * (BIRDS - 1) / 2 + 1 };
  FolClause *s[N];
  Term hole[HOLES], bird[BIRDS + 1], at[HOLES];
  u8 pos[HOLES] = { 0 }, neg[2] = { 1, 1 };
  u32 n = 0u;
  for (u32 h = 0; h < HOLES; h++) {
    hole[h] = t_c(LAB_C + 1u + h);
  }
  for (u32 b = 0; b <= BIRDS; b++) {
    bird[b] = t_c(LAB_C + 1u + HOLES + b);
  }
  for (u32 b = 0; b <= BIRDS; b++) {
    for (u32 h = 0; h < HOLES; h++) {
      at[h] = t_a2(LAB_N, bird[b], hole[h]);
    }
    s[b < BIRDS ? n++ : N - 1u] = cl_new(HOLES, at, pos);
  }
  for (u32 b = 0; b < BIRDS; b++) {
    for (u32 c = b + 1u; c < BIRDS; c++) {
      at[0] = t_a2(LAB_N, bird[b], t_v(0));
      at[1] = t_a2(LAB_N, bird[c], t_v(0));
      s[n++] = cl_new(2, at, neg);
    }
  }
  FolIgOpts o = opts(1e6);
  FolIg *g = fol_instgen(s, N, &o);
  int beside = 0;
  for (u32 k = 0; g != NULL && k < g->ncore; k++) {
    beside |= g->cl[g->core[k]].t == N - 1u;
  }
  check(g != NULL && g->status == FOL_IG_UNSAT && g->simps == 1u && core_instances(g) && !beside,
        "pigeons", "the preprocessed solve refutes with a core");
  printf("  pigeons: status %d, %u clause(s), core %u\n", g ? g->status : -1, g ? g->ncl : 0u, g ? g->ncore : 0u);
  fol_ig_free(g);
}

static void test_engine(void) {
  thvm_init();
  Term X = t_v(0), Y = t_v(1);
  Term a = t_c(LAB_A), b = t_c(LAB_B);
  u8 pp[3] = { 0, 0, 0 }, np[2] = { 1, 0 }, n1[1] = { 1 };

  // p(X) | q(X), ~p(X) | r(X, a), ~q(X) | r(X, a), ~r(b, Y).
  FolClause *s1[4];
  Term a1[2] = { t_a1(LAB_P, X), t_a1(LAB_Q, X) };
  Term a2[2] = { t_a1(LAB_P, X), t_a2(LAB_R, X, a) };
  Term a3[2] = { t_a1(LAB_Q, X), t_a2(LAB_R, X, a) };
  Term a4[1] = { t_a2(LAB_R, b, Y) };
  s1[0] = cl_new(2, a1, pp);
  s1[1] = cl_new(2, a2, np);
  s1[2] = cl_new(2, a3, np);
  s1[3] = cl_new(1, a4, n1);
  FolIgOpts o = opts(0.0);
  FolIg *g = fol_instgen(s1, 4, &o);
  check(g != NULL && g->status == FOL_IG_UNSAT && !g->full, "instgen_unsat",
        "Inst-Gen refutes the non-Horn set");
  check(g != NULL && g->rounds >= 1u && core_instances(g), "instgen_core",
        "a core of instances after at least one round");
  check(g != NULL && g->sat == NULL, "core_frees_solver",
        "the refutation releases its solver before the core solve");
  printf("  Inst-Gen, non-Horn: status %d, %u clause(s), core %u\n",
         g ? g->status : -1, g ? g->ncl : 0u, g ? g->ncore : 0u);
  fol_ig_free(g);

  // a = b, r(a, a), ~r(X, X) | s(X), ~s(b).
  FolClause *s2[4];
  Term e1[1] = { t_a2(FOL_LAB_EQ, a, b) };
  Term e2[1] = { t_a2(LAB_R, a, a) };
  Term e3[2] = { t_a2(LAB_R, X, X), t_a1(LAB_S, X) };
  Term e4[1] = { t_a1(LAB_S, b) };
  u8 z1[1] = { 0 };
  s2[0] = cl_new(1, e1, z1);
  s2[1] = cl_new(1, e2, z1);
  s2[2] = cl_new(2, e3, np);
  s2[3] = cl_new(1, e4, n1);
  g = fol_instgen(s2, 4, &o);
  int axiom = 0;
  for (u32 k = 0; g != NULL && k < g->ncore; k++) {
    axiom |= g->tm[g->cl[g->core[k]].t].src == IG_NONE;
  }
  check(g != NULL && g->status == FOL_IG_UNSAT && axiom && core_instances(g), "instgen_eq",
        "Inst-Gen refutes through an equality axiom");
  printf("  Inst-Gen, equality: status %d, core %u\n", g ? g->status : -1, g ? g->ncore : 0u);
  fol_ig_free(g);

  // p(X) | q(X), ~p(a): saturated by Inst-Gen, a Herbrand model by grounding.
  FolClause *s3[2] = { s1[0], NULL };
  Term m2[1] = { t_a1(LAB_P, a) };
  s3[1] = cl_new(1, m2, n1);
  g = fol_instgen(s3, 2, &o);
  check(g != NULL && g->status == FOL_IG_SAT && !g->full, "instgen_sat",
        "Inst-Gen saturates without a full grounding");
  fol_ig_free(g);
  FolIgOpts full = opts(1e6);
  g = fol_instgen(s3, 2, &full);
  check(g != NULL && g->status == FOL_IG_SAT && g->full, "ground_sat",
        "the full grounding gives a model");
  fol_ig_free(g);

  // next(a, b), next(b, c), ~next(X, Y) | ~p(X) | p(Y), p(a), ~p(c): the
  // step clause grounds at the two facts alone.
  Term c = t_c(LAB_C);
  FolClause *s5[5];
  Term g1[1] = { t_a2(LAB_N, a, b) };
  Term g2[1] = { t_a2(LAB_N, b, c) };
  Term g3[3] = { t_a2(LAB_N, X, Y), t_a1(LAB_P, X), t_a1(LAB_P, Y) };
  Term g4[1] = { t_a1(LAB_P, a) };
  Term g5[1] = { t_a1(LAB_P, c) };
  u8 nnp[3] = { 1, 1, 0 };
  s5[0] = cl_new(1, g1, z1);
  s5[1] = cl_new(1, g2, z1);
  s5[2] = cl_new(3, g3, nnp);
  s5[3] = cl_new(1, g4, z1);
  s5[4] = cl_new(1, g5, n1);
  g = fol_instgen(s5, 5, &full);
  check(g != NULL && g->full && g->status == FOL_IG_UNSAT && g->ncl == 6u, "guarded",
        "the step clause has two instances, at the facts");
  printf("  guarded grounding: status %d, %u clause(s)\n", g ? g->status : -1, g ? g->ncl : 0u);
  fol_ig_free(g);

  // a = b, p(a), ~p(b): the grounding has no substitution clause until the
  // model breaks one.
  FolClause *s6[3] = { s2[0], NULL, NULL };
  Term h2[1] = { t_a1(LAB_P, a) };
  Term h3[1] = { t_a1(LAB_P, b) };
  s6[1] = cl_new(1, h2, z1);
  s6[2] = cl_new(1, h3, n1);
  g = fol_instgen(s6, 3, &full);
  axiom = 0;
  for (u32 k = 0; g != NULL && k < g->ncore; k++) {
    axiom |= g->tm[g->cl[g->core[k]].t].src == IG_NONE;
  }
  check(g != NULL && g->full && g->status == FOL_IG_UNSAT && g->rounds >= 1u && axiom, "repair",
        "a repaired model refutes through a substitution instance");
  fol_ig_free(g);

  // r(c0, c1), .., r(c11, c12), transitivity, ~r(c0, c12): Inst-Gen builds
  // the path over many rounds, extending one model, and solves again only
  // when an instance is false in it.
  FolClause *s7[14];
  Term cs[13];
  for (u32 i = 0; i < 13u; i++) {
    cs[i] = t_c(LAB_C + 1u + i);
  }
  for (u32 i = 0; i < 12u; i++) {
    Term f[1] = { t_a2(LAB_N, cs[i], cs[i + 1u]) };
    s7[i] = cl_new(1, f, z1);
  }
  Term tr[3] = { t_a2(LAB_N, X, Y), t_a2(LAB_N, Y, t_v(2)), t_a2(LAB_N, X, t_v(2)) };
  Term gl7[1] = { t_a2(LAB_N, cs[0], cs[12]) };
  s7[12] = cl_new(3, tr, nnp);
  s7[13] = cl_new(1, gl7, n1);
  g = fol_instgen(s7, 14, &o);
  check(g != NULL && g->status == FOL_IG_UNSAT && !g->full && g->solves < g->rounds, "extend",
        "rounds under one model outnumber the solves");
  printf("  Inst-Gen path: status %d, %u round(s), %u solve(s)\n", g ? g->status : -1,
         g ? g->rounds : 0u, g ? g->solves : 0u);
  fol_ig_free(g);

  // Inst-Gen only, on a set whose grounding fits: left to the grounding.
  FolIgOpts igonly = opts(1e6);
  igonly.no_ground = 1u;
  g = fol_instgen(s5, 5, &igonly);
  check(g != NULL && g->status == FOL_IG_UNKNOWN && !g->full && g->ncl == 0u, "no_ground",
        "Inst-Gen alone declines a set the grounding decides");
  fol_ig_free(g);

  // p(f(X)): outside the fragment.
  Term f1[1] = { t_a1(LAB_P, t_a1(LAB_F, X)) };
  FolClause *s4[1] = { cl_new(1, f1, z1) };
  g = fol_instgen(s4, 1, &o);
  check(g != NULL && g->status == FOL_IG_UNKNOWN && g->why != NULL &&
            strstr(g->why, "function") != NULL,
        "function", "a function term leaves it undecided");
  fol_ig_free(g);

  FolIgOpts late = opts(0.0);
  late.poll = stop_now;
  g = fol_instgen(s1, 4, &late);
  check(g != NULL && g->status == FOL_IG_UNKNOWN, "poll", "a poll that stops leaves it undecided");
  fol_ig_free(g);
}

// --- FindProof ----------------------------------------------------------------

static char g_out[1 << 20];

static void slurp(int fd) {
  size_t n = 0;
  for (;;) {
    char sink[4096];
    ssize_t r = read(fd, sink, sizeof sink);
    if (r <= 0) {
      break;
    }
    size_t keep = (size_t)r;
    if (keep > sizeof g_out - 1 - n) {
      keep = sizeof g_out - 1 - n;
    }
    memcpy(g_out + n, sink, keep);
    n += keep;
  }
  g_out[n] = '\0';
}

// FindProof ARGV... in a forked child, stdout into g_out; env (NAME=VALUE)
// set there when not NULL.
static void run_findproof(int argc, char **argv, int lane, const char *env) {
  g_out[0] = '\0';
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
    if (lane) {
      setenv("THVM_ATP_EPR_SLICE", "2", 1);
    } else {
      unsetenv("THVM_ATP_EPR_SLICE");
    }
    if (env != NULL) {
      putenv((char *)env);
    }
    int rc = findproof_main(argc, argv);
    fflush(stdout);
    _exit(rc);
  }
  close(fd[1]);
  slurp(fd[0]);
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
}

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/epr/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static int has(const char *needle) {
  return strstr(g_out, needle) != NULL;
}

// The epr lane on path (named file): status want, and with a proof
// CheckProof verifies when proof is set.
static void lane_at(char *path, const char *file, const char *env, const char *want, int proof) {
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--proof", (char *)"--wall=20", path};
  run_findproof(5, fp, 1, env);
  char what[600];
  char status[64];
  snprintf(status, sizeof status, "SZS status %s ", want);
  snprintf(what, sizeof what, "want %s, got:\n%.400s", want, g_out);
  check(has(status), file, what);
  printf("  %s%s%s: %s\n", file, env ? ", " : "", env ? env : "",
         has(status) ? want : "(other)");
  if (!proof) {
    check(!has("SZS output start Proof"), file, "no proof");
    return;
  }
  check(has("SZS output end Proof") && has("sat_refutation"), file, "the refutation");
  const char *a = strstr(g_out, "% SZS output start");
  const char *b = strstr(g_out, "% SZS output end");
  if (a == NULL || b == NULL) {
    return;
  }
  b = strchr(b, '\n');
  char tmp[] = "/tmp/test_atp_epr_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, file, "mkstemp failed");
    return;
  }
  size_t len = (b != NULL) ? (size_t)(b + 1 - a) : strlen(a);
  check(write(fd, a, len) == (ssize_t)len, file, "short write");
  close(fd);
  char *cp[] = {(char *)"CheckProof", (char *)"--szs", tmp};
  run_findproof(3, cp, 0, NULL);
  unlink(tmp);
  snprintf(what, sizeof what, "want VerifiedGood from CheckProof, got:\n%.400s", g_out);
  check(has("SZS status VerifiedGood"), file, what);
}

static void lane(const char *file, const char *env, const char *want, int proof) {
  char path[1024];
  data_path(file, path, sizeof path);
  lane_at(path, file, env, want, proof);
}

// A chain of n facts next(s_i, s_i+1) carrying p from s0 to ~p(s_n): the
// core has 2n + 2 clauses, past one checked step's parents.
static void long_chain(u32 n) {
  char tp[] = "/tmp/test_atp_epr_chain_XXXXXX";
  int fd = mkstemp(tp);
  if (fd < 0) {
    check(0, "chain", "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  for (u32 i = 0; f != NULL && i < n; i++) {
    fprintf(f, "cnf(n%u, axiom, next(s%u, s%u)).\n", i, i, i + 1u);
  }
  if (f != NULL) {
    fprintf(f, "cnf(step, axiom, (~next(X, Y) | ~p(X) | p(Y))).\n");
    fprintf(f, "cnf(init, axiom, p(s0)).\n");
    fprintf(f, "cnf(goal, negated_conjecture, ~p(s%u)).\n", n);
    fclose(f);
  }
  lane_at(tp, "chain", NULL, "Unsatisfiable", 1);
  check(has("SZS status VerifiedGood"), "chain", "the chunked core checks");
  unlink(tp);
}

// The pigeonhole set of n holes as a problem file, with a proof to check.
static void pigeon_file(u32 n) {
  char tp[] = "/tmp/test_atp_epr_pigeons_XXXXXX";
  int fd = mkstemp(tp);
  if (fd < 0) {
    check(0, "pigeon file", "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  for (u32 b = 0; f != NULL && b <= n; b++) {
    fprintf(f, "cnf(b%u, axiom, (", b);
    for (u32 h = 0; h < n; h++) {
      fprintf(f, "%sin(b%u, h%u)", h == 0u ? "" : " | ", b, h);
    }
    fprintf(f, ")).\n");
    for (u32 c = 0; c < b; c++) {
      fprintf(f, "cnf(d%u_%u, axiom, (~in(b%u, H) | ~in(b%u, H))).\n", b, c, b, c);
    }
  }
  if (f != NULL) {
    fclose(f);
  }
  lane_at(tp, "pigeon file", NULL, "Unsatisfiable", 1);
  unlink(tp);
}

int main(void) {
  test_engine();
  test_ranges();
  test_pigeons();
  lane("theorem_eq.p", NULL, "Theorem", 1);
  lane("theorem_eq.p", "THVM_ATP_EPR_GROUND=0", "Theorem", 1);
  lane("unsat_cnf.p", NULL, "Unsatisfiable", 1);
  lane("unsat_cnf.p", "THVM_ATP_EPR_GROUND=0", "Unsatisfiable", 1);
  lane("guarded.p", NULL, "Unsatisfiable", 1);
  long_chain(700u);
  pigeon_file(8u);
  lane("sat_eq.p", NULL, "Satisfiable", 0);
  lane("sat_sorts.p", NULL, "Satisfiable", 0);
  lane("countersat.p", NULL, "CounterSatisfiable", 0);
  lane("countersat.p", "THVM_ATP_EPR_GROUND=0", "GaveUp", 0);
  lane("sat_distinct.p", NULL, "GaveUp", 0);
  lane("function.p", NULL, "GaveUp", 0);
  printf("test_atp_epr: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails == 0 ? 0 : 1;
}
