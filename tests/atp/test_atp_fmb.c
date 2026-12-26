// The finite model builder (tools/atp_cli/fmb.c) end to end: FindProof on
// the problems of tests/atp/data/fmb/ in forked children, run as the
// schedule's fmb lane (THVM_ATP_FMB_SLICE=2, what --fmb-slice=2 sets) or
// directly.  Models of size 2 and 3 (one with equality and a function) are
// claimed with a FiniteModel block; unit-equality input reaches the
// builder; a chain of 180 nested terms is split narrow; an equation between
// variables keeps the instances it satisfies out of the budget; 70 distinct
// constants are fixed in a sort of their own, and the portfolio's
// multi-sorted slot is offered only for a fixed sort past the size the
// single-sorted climb reached, its late slot not for a non-monotone climb
// refuted past FMB_DEEP_N and its constants; a monotone input's sizes
// passed by unsolved (the test hook g_fmb_pass) are revisited after the
// largest size is built, those below the model refuted; a non-monotone
// input passes none; a nest of 36 quantifiers is checked at size 2, a
// block of 70 existentials along its Skolem witnesses, and a record past
// the first probe again miniscoped; a theorem is never
// claimed; past the label range, a problem true when every atom is true is
// Satisfiable and one with a negation or a conjecture is not; the
// symmetry breaking numbers typed input's constants as declared and
// untyped input's as the text first names them, those on a chain of
// ground binary facts first and along it, each inferred sort's apart; the
// multi-sorted search grows a monotonic sort by a quarter after a cheap
// refutation; a record whose negation normal form passes FMB_NNF_MAX is
// not clausified again;
// the predicates the clause-level pure predicate cascade removes are
// constants of the printed model;
// a model the check rejects (the test hook g_fmb_corrupt negates the found
// predicate tables) is not printed; arithmetic (TFA), polymorphic (TF1)
// and higher-order (TH0) input is never claimed; THVM_ATP_FMB=0 makes the
// lane give up at once; a direct run runs no builder.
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

static char g_out[65536];

// FindProof's output on path (standard output in g_out) and its SZS
// status; lane runs it as the fmb lane, env is a NAME=VALUE pair or NULL,
// hooks sets the builder's test hooks in the child (HOOK_CORRUPT, HOOK_PASS).
#define HOOK_CORRUPT 1
#define HOOK_PASS    2
static void run(const char *path, int lane, const char *env, int hooks, char *status, size_t cap) {
  status[0] = '\0';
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
      setenv("THVM_ATP_FMB_SLICE", "2", 1);
    } else {
      unsetenv("THVM_ATP_FMB_SLICE");
    }
    if (env != NULL) {
      putenv((char *)env);
    }
    g_fmb_corrupt = (hooks & HOOK_CORRUPT) != 0;
    g_fmb_pass = (hooks & HOOK_PASS) != 0;
    char *argv[] = {(char *)"FindProof", (char *)"--szs", (char *)"--wall=20", (char *)path, NULL};
    int rc = findproof_main(4, argv);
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
    if (keep > sizeof g_out - 1 - n) {
      keep = sizeof g_out - 1 - n;
    }
    memcpy(g_out + n, sink, keep);
    n += keep;
  }
  g_out[n] = '\0';
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
  const char *s = strstr(g_out, "SZS status ");
  if (s != NULL) {
    s += strlen("SZS status ");
    size_t l = strcspn(s, " \n");
    snprintf(status, cap, "%.*s", (int)l, s);
  }
}

static int has(const char *needle) {
  return strstr(g_out, needle) != NULL;
}

static void test_fmb_chrono(void) {
  const char *env = getenv("THVM_FMB_CDCL_CHRONO");
  char *saved = env != NULL ? strdup(env) : NULL;
  enum { FREE = 101 };
  for (int enabled = 0; enabled <= 1; enabled++) {
    if (enabled) {
      setenv("THVM_FMB_CDCL_CHRONO", "1", 1);
    } else {
      unsetenv("THVM_FMB_CDCL_CHRONO");
    }
    Cdcl *solver = fmb_cdcl_new();
    check(solver != NULL, "fmb_chrono", "allocate the finite-model solver");
    if (solver == NULL) {
      continue;
    }
    for (u32 v = 0u; v < FREE; v++) {
      cdcl_new_var(solver);
    }
    u32 x = cdcl_new_var(solver), y = cdcl_new_var(solver);
    cdcl_bump_var(solver, x);
    for (u32 v = 0u; v < FREE; v++) {
      cdcl_bump_var(solver, v);
      cdcl_bump_var(solver, v);
    }
    solver->phase[x] = 1u;
    for (u32 sx = 0u; sx < 2u; sx++) {
      for (u32 sy = 0u; sy < 2u; sy++) {
        CdclLit pair[] = { cdcl_lit(x, sx), cdcl_lit(y, sy) };
        cdcl_add_clause(solver, pair, 2u);
      }
    }
    int result = cdcl_solve(solver, NULL, 0u, 8u);
    check(result == 0 && solver->chrono == enabled && solver->chronos == (u64)enabled,
          "fmb_chrono", "the option changes the jump path while preserving UNSAT");
    printf("  fmb_chrono=%d: %llu decisions, %llu chronological jumps\n", enabled,
           (unsigned long long)solver->decisions, (unsigned long long)solver->chronos);
    cdcl_free(solver);
  }
  if (saved != NULL) {
    setenv("THVM_FMB_CDCL_CHRONO", saved, 1);
    free(saved);
  } else {
    unsetenv("THVM_FMB_CDCL_CHRONO");
  }
}

static void test_fmb_reuse(void) {
  const char *opt = getenv("THVM_FMB_CDCL_REUSE");
  char *saved = opt ? strdup(opt) : NULL;
  const char *values[] = {NULL, "0", "1", "10"};
  for (u32 i = 0u; i < 4u; i++) {
    if (values[i]) {
      setenv("THVM_FMB_CDCL_REUSE", values[i], 1);
    } else {
      unsetenv("THVM_FMB_CDCL_REUSE");
    }
    Cdcl *model = fmb_cdcl_new();
    Cdcl *ordinary = cdcl_new();
    check(model && model->reuse == (i == 2u) && ordinary && !ordinary->reuse,
          "fmb_reuse", "only explicit model searches reuse a prefix");
    cdcl_free(model);
    cdcl_free(ordinary);
  }
  if (saved) {
    setenv("THVM_FMB_CDCL_REUSE", saved, 1);
    free(saved);
  } else {
    unsetenv("THVM_FMB_CDCL_REUSE");
  }
}

static void test_fmb_probe_resume(void) {
  Cdcl *sat = fmb_cdcl_new();
  check(sat != NULL, "probe_resume", "allocate the finite-model solver");
  if (sat == NULL) {
    return;
  }
  u32 a = cdcl_new_var(sat);
  u32 x = cdcl_new_var(sat);
  u32 y = cdcl_new_var(sat);
  check(a != CDCL_NONE && x != CDCL_NONE && y != CDCL_NONE,
        "probe_resume", "allocate the totality and decision variables");
  if (a == CDCL_NONE || x == CDCL_NONE || y == CDCL_NONE) {
    cdcl_free(sat);
    return;
  }

  // With the size active, choosing x forces opposite values for y.
  // Leave one conflict in the probe, so learning !act | !x suspends it.
  CdclLit act = cdcl_lit(a, 0);
  for (u32 sign = 0u; sign < 2u; sign++) {
    CdclLit row[] = {act ^ 1u, cdcl_lit(x, 1u), cdcl_lit(y, sign)};
    check(cdcl_add_clause(sat, row, 3u), "probe_resume", "add a guarded clause");
  }
  cdcl_bump_var(sat, x);
  sat->phase[x] = 1u;
  sat->conflicts = FMB_PROBE_CONFLICTS - 1u;
  g_fmb.sat = sat;
  g_fmb.start_n = 1u;
  g_fmb.probe = 1u;
  double saved = g_cli_fe_deadline;
  // No wall poll inside the tiny solver. Stop only at model verification.
  g_cli_fe_deadline = 1.0;
  int claimed = fmb_loop("", 2u, FMB_RESUME_SOLVE, act, 1);
  check(!claimed && !g_fmb_claimed && g_fmb.resumable && !g_fmb.stopped &&
        g_fmb.resume_phase == FMB_RESUME_SOLVE && g_fmb.cur_n == 2u && g_fmb.cur_act == act &&
        g_fmb.nopen == 0u && sat->conflicts == FMB_PROBE_CONFLICTS && sat->nlrn == 1u,
        "probe_resume", "retain the same size, assumption and learned clause on a work pause");
  if (g_fmb.resumable) {
    claimed = fmb_resume("", 1);
    check(!claimed && !g_fmb.probe && g_fmb.sat == sat && g_fmb.resumable && g_fmb.stopped &&
          g_fmb.cur_n == 2u && g_fmb.cur_act == act && g_fmb.resume_phase == FMB_RESUME_VERIFY &&
          sat->model != NULL && sat->model[x] == 0 && sat->conflicts == FMB_PROBE_CONFLICTS,
          "probe_resume", "resume search and reach a model without repeating the conflict");
  }
  fmb_reset();
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
  g_cli_fe_deadline = saved;
}

static void test_fmb_sorts_resume(void) {
  g_fmb.sat = fmb_cdcl_new();
  g_fmb_ms = calloc(1u, sizeof *g_fmb_ms);
  if (g_fmb_ms) {
    g_fmb_ms->q = calloc(1u, sizeof *g_fmb_ms->q);
  }
  if (!g_fmb.sat || !g_fmb_ms || !g_fmb_ms->q) {
    check(0, "sorts_resume", "allocate the two model searches");
    fmb_reset();
    return;
  }
  FmbMs *ms = g_fmb_ms;
  g_fmb.ms_tried = 1u;
  ms->nsorts = ms->ndim = 1u;
  ms->cap[0] = 19u;
  ms->fixed[0] = 1u;
  ms->qcap = ms->nq = 1u;
  ms->q[0].ix = 7u;
  check(!fmb_pause_sorts(12u), "sorts_resume", "an allocation failure cannot save a vector");
  g_fmb.stopped = 1;
  ms->done = 1u;
  check(!fmb_pause_sorts(12u), "sorts_resume", "ignore an exhausted queue");
  ms->done = 0u;
  int saved = fmb_pause_sorts(12u);
  check(saved && fmb_ms_promising() && g_fmb.cur_n == 11u &&
        g_fmb.resume_phase == FMB_RESUME_SORTS, "sorts_resume",
        "retain the vector frontier after an incomplete uniform grounding");
  if (saved) {
    double wall = g_cli_fe_deadline;
    g_cli_fe_deadline = 1.0;
    g_fmb.resumable = 1u;
    int claim = fmb_resume("", 1);
    check(!claim && g_fmb.resumable && g_fmb.resume_phase == FMB_RESUME_SORTS &&
          g_fmb_ms == ms && ms->nq == 1u && ms->q[0].ix == 7u &&
          g_fmb.cur_n == 11u, "sorts_resume",
          "a second wall leaves the same vector and cannot enter the partial size");
    if (g_fmb_ms == ms && g_fmb.resumable) {
      ms->done = 1u;
      g_cli_fe_deadline = 0.0;
      check(!fmb_resume("", 1) && !g_fmb.resumable && !g_fmb_ms && !g_fmb.sat,
            "sorts_resume", "exhausting the queue discards the partial size");
    }
    g_cli_fe_deadline = wall;
  }
  fmb_reset();
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
}

static void test_fmb_verify_resume(void) {
  Cdcl *sat = fmb_cdcl_new();
  check(sat != NULL, "verify_resume", "allocate the finite-model solver");
  if (sat == NULL) {
    return;
  }
  u32 activation = cdcl_new_var(sat);
  u32 free_var = cdcl_new_var(sat);
  check(activation != CDCL_NONE && free_var != CDCL_NONE,
        "verify_resume", "allocate the activation and decision variables");
  if (activation == CDCL_NONE || free_var == CDCL_NONE) {
    cdcl_free(sat);
    return;
  }
  CdclLit act = cdcl_lit(activation, 0);
  g_fmb.sat = sat;
  g_fmb.start_n = 1u;
  double saved = g_cli_fe_deadline;
  // This tiny SAT instance finishes before its first poll. The claim sees
  // an already-expired deadline, without relying on process timing.
  g_cli_fe_deadline = 1.0;
  int claimed = fmb_loop("", 2u, FMB_RESUME_SOLVE, act, 1);
  check(claimed == 0 && !g_fmb_claimed && g_fmb.resumable && g_fmb.stopped &&
        g_fmb.cur_n == 2u && g_fmb.cur_act == act && g_fmb.resume_phase == FMB_RESUME_VERIFY,
        "verify_resume", "the timed-out uniform candidate keeps its suspended size and assignment");
  if (g_fmb.resumable) {
    const signed char *model = sat->model;
    u64 decisions = sat->decisions;
    claimed = fmb_resume("", 1);
    check(claimed == 0 && !g_fmb_claimed && g_fmb.resumable && g_fmb.stopped &&
          sat->model == model && model != NULL && decisions > 0u && sat->decisions == decisions,
          "verify_resume", "a second expiry keeps the exact model without another SAT solve");
  }

  if (g_fmb.sat != NULL) {
    g_fmb.stopped = 0;
    g_fmb.nopen = 1u;
    g_fmb.open_n[0] = 2u;
    g_fmb.open_act[0] = act;
    g_fmb.open_budget[0] = 8u;
    int revisit = fmb_revisit("", 2u);
    check(revisit == 0 && !g_fmb_claimed && g_fmb.stopped && g_fmb.nopen == 1u &&
          g_fmb.open_n[0] == 2u && g_fmb.open_act[0] == act && g_fmb.open_budget[0] == 8u,
          "verify_resume", "revisit expiry leaves the open size and its budget intact");
  }

  g_fmb.stopped = 0;
  const u8 size[] = {2u, 3u};
  FmbMsQ queue[] = {{.ix = 0u}};
  FmbMs ms = {.nsorts = 2u, .q = queue, .nq = 1u, .qcap = 1u};
  u32 ix = fmb_ms_pop(&ms);
  claimed = fmb_ms_try_claim(&ms, ix, size, NULL, NULL, "");
  check(claimed == 0 && !g_fmb_claimed && g_fmb.stopped && !ms.done &&
        ms.nq == 1u && queue[0].ix == ix && queue[0].cost == -1.0,
        "verify_resume", "multi-sorted expiry puts the same vector back at the queue head");

  fmb_reset();
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
  g_cli_fe_deadline = saved;
}

// Enumerate every three-coordinate assignment independently of the
// packed elimination. Two laws restrict a factor set and a goal must
// have a nonzero value on at least one of the remaining assignments.
static u32 ext_dot(u32 x, u32 y, u32 q) {
  u32 dot = 0u;
  for (u32 j = 0; j < 3u; j++) {
    dot += (x % q) * (y % q);
    x /= q;
    y /= q;
  }
  return dot % q;
}

static int ext_pivot(FmbExtensionSpace *p, u32 x, FmbExtRow *r) {
  for (u32 j = 1u; j <= 3u; j++) {
    fmb_ext_include(p, r, 1u, j, (u8)(x % p->prime));
    x /= p->prime;
  }
  return fmb_ext_reduce(p, r);
}

static void test_fmb_extensions(void) {
  FmbExtensionSpace p = {.b = 4u, .dim = 1u, .cols = 3u, .words = 1u};
  for (u32 q = 2u; q <= 3u; q++) {
    p.prime = q;
    u32 count = q * q * q;
    for (u32 a = 0; a < count; a++) {
      for (u32 b = 0; b < count; b++) {
        memset(p.basis, 0, 3u * sizeof(FmbExtRow));
        for (u32 i = 0u; i < 2u; i++) {
          FmbExtRow law = {0};
          int pivot = ext_pivot(&p, i ? b : a, &law);
          if (pivot >= 0) {
            p.basis[pivot] = law;
          }
        }
        for (u32 c = 0; c < count; c++) {
          int possible = 0;
          for (u32 x = 0; x < count; x++) {
            if (!ext_dot(a, x, q) && !ext_dot(b, x, q) && ext_dot(c, x, q)) {
              possible = 1;
              break;
            }
          }
          FmbExtRow goal = {0};
          int pivot = ext_pivot(&p, c, &goal);
          int ok = (pivot >= 0) == possible;
          if (pivot >= 0) {
            p.basis[pivot] = goal;
            u8 f[3] = {0};
            fmb_ext_solve(&p, pivot, f);
            u32 witness = f[0] + q * (f[1] + q * f[2]);
            ok &= !ext_dot(a, witness, q) && !ext_dot(b, witness, q) && ext_dot(c, witness, q);
            p.basis[pivot] = (FmbExtRow){0};
          }
          check(ok, "factor-set", "span and back substitution agree with enumeration");
        }
      }
    }
  }
  p.prime = 2u;
  p.dim = 3u;
  p.b = 8u;
  FmbExtRow r = {0};
  fmb_ext_include(&p, &r, 4u, 1u, 7u);
  check(r.pos[0] == (1ull << 63u) && r.pos[1] == 3u, "factor-set", "cell crosses words");
  fmb_ext_include(&p, &r, 4u, 1u, 7u);
  check(!r.pos[0] && !r.pos[1], "factor-set", "double occurrence cancels");
}

static void test_fmb_ortholattice(void) {
  LatSat p = {0};
  LatSearch s = {.ortho = 1, .goal = {.vars = 2, .lhs = 0, .rhs = 1}};
  check(!fmb_lat_prepare_ex(&p, &s.goal, 5u, 1) && p.sat == NULL, "ortholattice",
        "complement pairs need even size");
  check(!fmb_lat_prepare_ex(&p, &s.goal, 4u, 1) && p.sat == NULL, "ortholattice",
        "two fresh pairs and the bounds need six points");
  int prepared = fmb_lat_prepare_ex(&p, &s.goal, 6u, 1);
  check(prepared, "ortholattice", "prepare a six-element table");
  if (!prepared) {
    return;
  }
  int solved = fmb_lat_sat(&p, &s);
  check(solved && s.witness[0] == 2u && s.witness[1] == 4u, "ortholattice",
        "goal names the first two independent pairs");
  int valid = solved;
  for (u32 a = 0; a < s.n; a++) {
    valid &= s.table[LAT_COMP][a][a] == (a ^ 1u) &&
             s.table[0][a][a ^ 1u] == 0u && s.table[1][a][a ^ 1u] == 1u;
    for (u32 b = 0; b < s.n; b++) {
      valid &= s.table[0][a][s.table[1][a][b]] == a &&
               s.table[1][a][s.table[0][a][b]] == a &&
               s.table[1][a][b] == (s.table[0][a ^ 1u][b ^ 1u] ^ 1u);
    }
  }
  check(valid, "ortholattice", "bounds, absorption and complement reversal");
  fmb_lat_release(&p);
}

static u8 lattice_diamond(u32 f, u8 x, u8 y) {
  if (x == y || y == (f ? 0u : 4u)) {
    return x;
  }
  if (x == (f ? 0u : 4u)) {
    return y;
  }
  return f ? 4u : 0u;
}

// A slow fixed point independent of the queue, including partial words.
static void test_lattice_incremental(LoState *s) {
  enum { N = 79 };
  u8 le[N][N] = {{0}};
  lo_reset(s);
  for (u32 n = 0u; n < 8u; n++) {
    lo_term(s, n + 2u, 0u, 0u);
  }
  s->goal.vars = 8u;
  s->goal_pair = (LoPair){6u, 7u};
  u32 r = 17u;
  for (u32 k = 0u; k < 8u; k++) {
    while (s->n < 58u + 7u * (k / 2u)) {
      r = 1664525u * r + 1013904223u;
      u16 a = (r >> 8u) % s->n;
      u16 b = (r >> 16u) % s->n;
      if (a != 6u && a != 7u && b != 6u && b != 7u) {
        lo_term(s, r & 1u, a, b);
      }
    }
    u16 x = 8u + k, y = 55u - k;
    lo_fact(s, x, y, 1);
    le[x][y] = le[y][x] = 1u;
    for (u16 i = 0u; i < s->n; i++) {
      LoTerm t = s->term[i];
      le[i][i] = 1u;
      if (!t.op) {
        le[i][t.a] = le[i][t.b] = 1u;
      } else if (t.op == 1u) {
        le[t.a][i] = le[t.b][i] = 1u;
      }
    }
    int changed;
    do {
      changed = 0;
      for (u16 i = 0u; i < s->n; i++) {
        LoTerm t = s->term[i];
        for (u16 j = 0u; j < s->n; j++) {
          if (!t.op && le[j][t.a] && le[j][t.b] && !le[j][i]) {
            changed = le[j][i] = 1;
          }
          if (t.op == 1u && le[t.a][j] && le[t.b][j] && !le[i][j]) {
            changed = le[i][j] = 1;
          }
          if (le[j][i]) {
            for (u16 z = 0u; z < s->n; z++) {
              if (le[i][z] && !le[j][z]) {
                changed = le[j][z] = 1;
              }
            }
          }
        }
      }
    } while (changed);
    int ok = !lo_close(s) && !s->stop;
    for (u16 i = 0u; i < s->n; i++) {
      for (u16 j = 0u; j < s->n; j++) {
        ok &= !!s->why[i][j] == le[i][j];
      }
    }
    check(ok, "lattice_order", "incremental closure agrees with the full fixed point");
    if (s->n <= LO_FRONT) {
      lo_bounds(s, s->n);
      for (u16 i = 8u; i < s->n; i++) {
        LoTerm t = s->term[i];
        LoBounds p = lo_compare(s, t.op, s->bound[t.a], s->bound[t.b]);
        int agrees = 1;
        for (u16 j = 0u; j < s->n; j++) {
          agrees &= ((p.above >> j) & 1u) == le[i][j] && ((p.below >> j) & 1u) == le[j][i];
        }
        check(agrees, "lattice_order", "bit comparison propagates extra equations");
      }
    }
  }
}

// The interval heuristic creates terms only. In the diamond with
// a, b and c the three atoms, x = a * (b + c) denotes a. Then
// b * (x + c) = b and c + (a * b) = c are incomparable.
static void test_lattice_interval(LoState *s) {
  lo_reset(s);
  s->goal.vars = 3u;
  u16 a = lo_term(s, 2u, 0u, 0u);
  u16 b = lo_term(s, 3u, 0u, 0u);
  u16 c = lo_term(s, 4u, 0u, 0u);
  u16 x = lo_term(s, 0u, a, lo_term(s, 1u, b, c));
  u16 r = lo_term(s, 1u, c, lo_term(s, 0u, a, b));
  s->goal_pair = (LoPair){x, r};
  check(!lo_close(s) && !s->stop, "lattice_order", "open interval");
  u8 domain[LO_FRONT];
  lo_bounds(s, s->n);
  u32 size = lo_intervals(s, s->n, domain);
  u32 count = s->n;
  u16 l = lo_term(s, 0u, b, lo_term(s, 1u, x, c));
  check(s->n == count && size == s->goal.vars, "lattice_order", "interval adds a comparison target");
  check(!lo_close(s) && !s->stop && !s->why[l][r] && !s->why[r][l],
        "lattice_order", "interval does not supply an inequality");
}

static void test_lattice_order(void) {
  LoState *s = calloc(1u, sizeof *s);
  check(s != NULL, "lattice_order", "allocate bounded diagram");
  if (!s) {
    return;
  }
  s->end = cli_wall_now() + 5.0;
  s->goal.vars = 3u;
  s->goal_pair = (LoPair){0u, 1u};
  for (u16 i = 0u; i < 3u; i++) {
    lo_term(s, i + 2u, 0u, 0u);
  }
  for (u16 i = 0u; s->n < LO_FRONT; i++) {
    u16 a = i % s->n;
    for (u16 b = 0u; b <= a && s->n < LO_FRONT; b++) {
      lo_term(s, 0u, a, b);
      if (s->n < LO_FRONT) {
        lo_term(s, 1u, a, b);
      }
    }
  }
  check(!lo_close(s) && !s->stop, "lattice_order", "distinct free generators");
  lo_bounds(s, s->n);
  for (u16 i = 3u; i < LO_FRONT; i++) {
    LoTerm t = s->term[i];
    LoBounds p = lo_compare(s, t.op, s->bound[t.a], s->bound[t.b]);
    check(p.above == s->bound[i].above && p.below == s->bound[i].below,
          "lattice_order", "bit comparison agrees with closure on all 64 terms");
  }
  // All assignments in the nondistributive five-element diamond.
  for (u32 n = 0u; n < 125u; n++) {
    u8 val[LO_FRONT] = {n % 5u, n / 5u % 5u, n / 25u};
    for (u16 i = 3u; i < LO_FRONT; i++) {
      LoTerm t = s->term[i];
      val[i] = lattice_diamond(t.op, val[t.a], val[t.b]);
    }
    int ok = 1;
    for (u32 j = 0u; j < s->tail; j++) {
      LoPair e = s->queue[j];
      ok &= lattice_diamond(0u, val[e.x], val[e.y]) == val[e.x];
    }
    check(ok, "lattice_order", "all derived comparisons hold in the diamond");
  }
  test_lattice_interval(s);
  test_lattice_incremental(s);
  s->end = 0.0;
  check(!lo_close(s) && s->stop, "lattice_order", "expired diagram does no further work");
  free(s);
}

static void test_lattice_complement(void) {
  LoState *s = calloc(1u, sizeof *s);
  check(s != NULL, "lattice_order", "allocate the complement diagram");
  if (!s) {
    return;
  }
  s->end = cli_wall_now() + 30.0;
  s->op[LAT_LOW] = 3u;
  s->op[LAT_HIGH] = 4u;
  s->lc.row[0] = 1;
  s->lc.row[1] = 2;
  for (u32 n = 0u; n < 64u; n++) {
    lo_reset(s);
    s->lc.f = n >> 5u;
    u32 f = (n >> 4u) & 1u;
    u16 v[3];
    for (u32 i = 0u; i < 3u; i++) {
      v[i] = lo_term(s, i + 2u, 0u, 0u);
      if ((n >> i) & 1u) {
        v[i] = lc_comp(s, v[i]);
      }
    }
    u16 x = v[0], y = v[1], z = v[2];
    u16 l = lo_term(s, f, x, lo_term(s, 1u - f, y, z));
    u16 a = lo_term(s, f, x, y);
    u16 b = lo_term(s, f, x, (n & 8u) ? lc_neg(s, z) : z);
    s->goal_pair = (LoPair){l, lo_term(s, 1u - f, a, b)};
    int ok = lc_decide(s);
    check(ok == !(n & 8u) && !s->stop, "lattice_order", "signed distribution and false variants");

    // Evaluate every order claim on all eight assignments in parallel.
    const u8 leaves[] = {0xaa, 0xcc, 0xf0, 0x00, 0xff};
    u8 val[LO_TERMS];
    for (u32 i = 0u; i < s->n; i++) {
      LoTerm t = s->term[i];
      if (t.op == LO_COMP) {
        val[i] = (u8)~val[t.a];
      } else if (t.op < 2u) {
        val[i] = t.op ? val[t.a] | val[t.b] : val[t.a] & val[t.b];
      } else {
        val[i] = leaves[t.op - 2u];
      }
    }
    int valid = 1;
    for (u32 j = 0u; j < s->tail; j++) {
      LoPair p = s->queue[j];
      valid &= !(val[p.x] & ~val[p.y]);
    }
    check(valid, "lattice_order", "every conditional comparison holds on the Boolean cube");
  }
  free(s);
}

// Binary relations on two points form a noncommutative example.
// Enumerate the largest residuals by testing all sixteen candidates.
static u32 rel_product(u32 a, u32 b) {
  u32 c = 0u;
  for (u32 i = 0u; i < 2u; i++) {
    for (u32 j = 0u; j < 2u; j++) {
      for (u32 k = 0u; k < 2u; k++) {
        if ((a & (1u << (2u * i + k))) && (b & (1u << (2u * k + j)))) {
          c |= 1u << (2u * i + j);
        }
      }
    }
  }
  return c;
}

static void test_lattice_relations(void) {
  u32 mul[16][16], l[16][16] = {0}, r[16][16] = {0};
  for (u32 a = 0u; a < 16u; a++) {
    for (u32 b = 0u; b < 16u; b++) {
      mul[a][b] = rel_product(a, b);
      for (u32 c = 0u; c < 16u; c++) {
        if (!(mul[a][b] & ~c)) {
          l[a][c] |= b;
          r[c][b] |= a;
        }
      }
    }
  }
  LoState *s = calloc(1u, sizeof *s);
  LrDiagram *d = calloc(1u, sizeof *d);
  check(s && d, "residual", "allocate the relation diagram");
  if (!s || !d) {
    free(s);
    free(d);
    return;
  }
  s->end = cli_wall_now() + 30.0;
  s->goal_pair = (LoPair){LO_GROUND - 1u, LO_GROUND - 1u};
  u16 x = lo_term(s, 2u, 0u, 0u);
  u16 y = lo_term(s, 3u, 0u, 0u);
  u16 z = lo_term(s, 4u, 0u, 0u);
  u16 e = lo_term(s, 5u, 0u, 0u);
  s->lr.unit[0] = s->lr.unit[1] = e;
  s->lr.id[0] = s->lr.id[1] = s->lr.assoc = 1;
  s->lr.in[0] = s->lr.in[1] = 1;
  u16 xy = lo_term(s, LO_MUL, x, y);
  u16 yx = lo_term(s, LO_MUL, y, x);
  u16 yz = lo_term(s, LO_MUL, y, z);
  u16 a = lo_term(s, LO_MUL, xy, z);
  u16 b = lo_term(s, LO_MUL, x, yz);
  u16 m = lo_term(s, 0u, x, y), j = lo_term(s, 1u, x, y);
  u16 lower = lo_term(s, LO_LEFT, j, m);
  u16 upper = lo_term(s, LO_LEFT, m, j);
  lo_term(s, LO_RIGHT, m, j);
  lo_term(s, LO_RIGHT, j, m);
  lo_term(s, LO_LEFT, x, a);
  lo_term(s, LO_RIGHT, b, z);
  lo_term(s, LO_LEFT, e, y);
  lo_term(s, LO_RIGHT, z, e);
  lo_term(s, LO_MUL, m, lower);
  lo_term(s, LO_MUL, j, upper);
  lr_start(s, d);
  lr_close(s, d);
  check(!s->stop && s->why[a][b] && s->why[b][a] && s->why[lower][upper],
        "residual", "association and mixed variance fire");
  check(!s->why[xy][yx] && !s->why[yx][xy], "residual", "composition need not commute");
  for (u32 mask = 0u; mask < 4096u; mask++) {
    u32 v[LR_N] = {mask & 15u, (mask >> 4u) & 15u, mask >> 8u, 9u};
    for (u16 i = 4u; i < s->n; i++) {
      LoTerm t = s->term[i];
      u32 p = v[t.a], q = v[t.b];
      switch (t.op) {
        case 0u:       v[i] = p & q; break;
        case 1u:       v[i] = p | q; break;
        case LO_MUL:   v[i] = mul[p][q]; break;
        case LO_LEFT:  v[i] = l[p][q]; break;
        case LO_RIGHT: v[i] = r[p][q]; break;
        default:       abort();
      }
    }
    int valid = 1;
    for (u16 i = 0u; i < s->n; i++) {
      for (u16 k = 0u; k < s->n; k++) {
        if (s->why[i][k] && (v[i] & ~v[k])) {
          valid = 0;
        }
        for (u64 bs = d->upper[i][k]; bs; bs &= bs - 1u) {
          if (mul[v[i]][v[k]] & ~v[__builtin_ctzll(bs)]) {
            valid = 0;
          }
        }
      }
    }
    check(valid, "residual", "every pair and triple holds under this assignment");
  }
  free(d);
  free(s);
}

static void test_fmb_print_projection(void) {
  u32 vals[6561];
  u8 skip[FMB_MAX_ARITY] = {0};
  FmbSym p = {.arity = 12u, .pred = 1u, .val = vals};
  for (u32 i = 0u; i < 4096u; i++) {
    vals[i] = ((i >> 11) ^ (i >> 9) ^ i) & 1u;
  }
  check(fmb_output_rows(&p, 2u, 12u, skip) == 8u, "project", "three live positions");
  for (u32 j = 0u; j < 12u; j++) {
    check(skip[j] == (j != 0u && j != 2u && j != 11u), "project", "preserve non-adjacent arguments");
  }
  char *out = NULL;
  size_t len = 0u;
  FILE *fp = open_memstream(&out, &len);
  if (fp != NULL) {
    fmb_print_table(fp, "rel", &p, 1u, 12u, 2u);
    fclose(fp);
  }
  check(out && len < 1024u && strstr(out, "! [X2: $i,X4: $i,") && strstr(out, "X11: $i] : (") &&
        strstr(out, "~rel('fmb_$i_1',X2,'fmb_$i_1',X4,X5,X6,X7,X8,X9,X10,X11,'fmb_$i_1')") &&
        strstr(out, "& rel('fmb_$i_2',X2,'fmb_$i_1',X4,X5,X6,X7,X8,X9,X10,X11,'fmb_$i_1')"),
        "project", "use one variable per omitted column and preserve polarity");
  free(out);

  FmbSym f = {.arity = 8u, .val = vals};
  for (u32 i = 0u; i < 6561u; i++) {
    vals[i] = (i / 3u) % 3u;
  }
  check(fmb_output_rows(&f, 3u, 8u, skip) == 3u && !skip[6], "project", "three-element function");
  for (u32 i = 0u; i < 6561u; i++) {
    u32 e[8], x = i;
    for (u32 j = 8u; j-- > 0u;) {
      e[j] = skip[j] ? 0u : (x % 3u);
      x /= 3u;
    }
    check(vals[i] == fmb_table(&f, e, 8u, 3u), "project", "same value on every tuple");
  }
  out = NULL;
  len = 0u;
  fp = open_memstream(&out, &len);
  if (fp != NULL) {
    fmb_print_table(fp, "op", &f, 2u, 8u, 3u);
    fclose(fp);
  }
  check(out && strstr(out, "op(X1,X2,X3,X4,X5,X6,'fmb_$i_3',X8) = 'fmb_$i_3'"),
        "project", "function value and argument order");
  free(out);
  vals[6560] = 0u;
  check(fmb_output_rows(&f, 3u, 8u, skip) == 6561u, "project", "one changed entry prevents grouping");
  memset(vals, 0, sizeof vals);
  check(fmb_output_rows(&p, 2u, 12u, skip) == 1u, "project", "uniform relation");
  check(fmb_output_rows(NULL, 2u, 64u, skip) == 1u && skip[63],
        "project", "absent table uses a constant without enumerating the domain power");
  check(fmb_output_rows(NULL, 3u, 2u, skip) == 9u && !skip[0] && !skip[1],
        "project", "small tables keep their original spelling");
}

int main(void) {
  test_fmb_print_projection();
  test_lattice_order();
  test_lattice_relations();
  test_lattice_complement();
  test_fmb_ortholattice();
  test_fmb_extensions();
  test_fmb_chrono();
  test_fmb_reuse();
  test_fmb_probe_resume();
  test_fmb_verify_resume();
  test_fmb_sorts_resume();
  char st[64];
  const char *d = "tests/atp/data/fmb/";
  char path[256];

  snprintf(path, sizeof path, "%ssize2.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0, "size2", "Satisfiable");
  check(has("% SZS output start FiniteModel"), "size2", "a FiniteModel block");
  check(has("'fmb_$i_2'") && !has("'fmb_$i_3'"), "size2", "a domain of two elements");
  check(has("tff(predicate_p,axiom,") && has("tff(declare_a,type,a: $i).") &&
        has("tff(a_definition,axiom,a = 'fmb_$i_"), "size2", "the tables, in the problem's spelling");
  printf("  size2.p: %s\n", st);

  snprintf(path, sizeof path, "%ssize3_eq.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "CounterSatisfiable") == 0, "size3_eq", "CounterSatisfiable");
  check(has("'fmb_$i_3'") && !has("'fmb_$i_4'"), "size3_eq", "a domain of three elements");
  check(has("tff(function_f,axiom,") && has("tff(predicate_r,axiom,") &&
        has("tff('distinct_domain_$i',axiom,"), "size3_eq", "the function and predicate tables");
  printf("  size3_eq.p: %s\n", st);

  // The clause-level pure predicate cascade (fof_updr) makes p and q,
  // which occur with both polarities in the formulas, constants: p true,
  // q false; the model the builder checks and prints says so.
  snprintf(path, sizeof path, "%supdr_cascade.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "CounterSatisfiable") == 0, "updr_cascade", "CounterSatisfiable");
  check(has("tff(predicate_p,axiom,! [X1: $i] : p(X1)).") &&
            has("tff(predicate_q,axiom,! [X1: $i] : ~q(X1))."),
        "updr_cascade", "p and q as the cascade's constants");
  printf("  updr_cascade.p: %s\n", st);

  snprintf(path, sizeof path, "%sueq_sat.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("tff(function_f,axiom,"), "ueq_sat",
        "unit equality reaches the builder");
  printf("  ueq_sat.p: %s\n", st);

  snprintf(path, sizeof path, "%sdeep_chain.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_2'") && !has("'fmb_$i_3'"), "deep_chain",
        "a 180-variable definition chain split narrow enough to ground size 2");
  printf("  deep_chain.p: %s\n", st);

  snprintf(path, sizeof path, "%sdistinct_sort.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_70'") && !has("'fmb_$i_71'"), "distinct_sort",
        "70 distinct constants fixed in a sort of their own");
  printf("  distinct_sort.p: %s\n", st);

  snprintf(path, sizeof path, "%sat_most_six.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_6'") && !has("'fmb_$i_7'"), "at_most_six",
        "instances an equation satisfies do not count against the budget");
  printf("  at_most_six.p: %s\n", st);
  {
    FmbWalk g = {.nv = 4u, .neq = 4u, .eq = {{0, 1, 0}, {1, 3, 0}, {0, 3, 0}, {2, 3, 1}}};
    u32 var, seen = 0u;
    u32 q = fmb_apart(&g, &var);
    for (u32 k = 0u; k < 4u; k++) {
      g.size[k] = 4u;
    }
    for (int more = fmb_walk_first(&g); more; more = fmb_walk_next(&g)) {
      check(g.e[0] != g.e[1] && g.e[1] != g.e[3] && g.e[0] != g.e[3] && g.e[2] == g.e[3], "walk",
            "every equation is open");
      seen++;
    }
    check(q == 3u && var != 2u && seen == 24u, "walk", "4 * 3 * 2 assignments");
    check(fmb_apart_share(3u, 4u) * 64.0 == 24.0 && fmb_apart_share(5u, 4u) == 0.0, "walk", "their share");
  }

  // The portfolio's multi-sorted slot (fmb_ms_promising): a sort fixed at
  // a constant count past the size the single-sorted climb reached.
  {
    FmbMs ms;
    memset(&ms, 0, sizeof ms);
    ms.nsorts = ms.ndim = 2u;
    ms.fixed[1] = 1u;
    ms.cap[1] = 19u;
    FmbMs *saved_ms = g_fmb_ms;
    u32 saved_n = g_fmb.cur_n;
    g_fmb_ms = &ms;
    g_fmb.cur_n = 9u;
    int ahead = fmb_ms_promising();
    g_fmb.cur_n = 19u;
    int reached = fmb_ms_promising();
    ms.fixed[1] = 0u;
    g_fmb.cur_n = 9u;
    int unfixed = fmb_ms_promising();
    ms.fixed[1] = 1u;
    ms.done = 1u;
    int spent = fmb_ms_promising();
    g_fmb_ms = saved_ms;
    g_fmb.cur_n = saved_n;
    check(ahead && !reached && !unfixed && !spent, "ms_promising",
          "only a fixed sort past the climb, with vectors left");
    printf("  ms_promising: ahead %d, reached %d, unfixed %d, spent %d\n", ahead, reached, unfixed, spent);
  }

  // A late slot skips a deep climb (fmb_deep): non-monotone input, every
  // size up to FMB_DEEP_N refuted and past its constants.
  {
    Fmb saved = g_fmb;
    FmbMs *saved_ms = g_fmb_ms;
    FmbSym sym[12];
    memset(sym, 0, sizeof sym);
    memset(&g_fmb, 0, sizeof g_fmb);
    g_fmb_ms = NULL;
    g_fmb.sat = cdcl_new();
    g_fmb.sym = sym;
    g_fmb.nsym = 3u;
    g_fmb.refuted_n = FMB_DEEP_N;
    int deep = fmb_deep();
    g_fmb.refuted_n = FMB_DEEP_N - 1u;
    int shallow = fmb_deep();
    g_fmb.refuted_n = FMB_DEEP_N;
    g_fmb.mono = 1u;
    int mono = fmb_deep();
    g_fmb.mono = 0u;
    FmbMs ms;
    memset(&ms, 0, sizeof ms);
    g_fmb_ms = &ms;
    int vectors = fmb_deep();
    g_fmb_ms = NULL;
    g_fmb.nsym = 12u;
    int consts = fmb_deep();
    cdcl_free(g_fmb.sat);
    g_fmb = saved;
    g_fmb_ms = saved_ms;
    check(deep && !shallow && !mono && !vectors && !consts, "deep",
          "only a non-monotone climb refuted past FMB_DEEP_N and its constants, no vector left");
    printf("  deep: deep %d, shallow %d, mono %d, vectors left %d, 12 constants %d\n", deep, shallow, mono,
           vectors, consts);
  }

  snprintf(path, sizeof path, "%stheorem.p", d);
  run(path, 0, NULL, 0, st, sizeof st);
  check(strcmp(st, "Theorem") == 0 || strcmp(st, "GaveUp") == 0, "theorem", "Theorem or GaveUp");
  check(!has("FiniteModel"), "theorem", "no model");
  printf("  theorem.p, direct: %s\n", st);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "GaveUp") == 0 && !has("FiniteModel"), "theorem", "the lane gives up");
  printf("  theorem.p: %s\n", st);

  snprintf(path, sizeof path, "%ssize2.p", d);
  run(path, 1, NULL, HOOK_PASS, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_2'") && !has("'fmb_$i_3'"), "pass_mono",
        "a size passed by, read back from the tables of the largest size");
  printf("  size2.p, every size passed by: %s\n", st);

  snprintf(path, sizeof path, "%sfive_distinct.p", d);
  run(path, 1, NULL, HOOK_PASS, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_5'") && !has("'fmb_$i_6'"), "pass_refuted_below",
        "the sizes passed by below the model refuted on revisit");
  printf("  five_distinct.p, every size passed by: %s\n", st);

  snprintf(path, sizeof path, "%sdeep_nest.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_2'"), "deep_nest",
        "a nest of 36 quantifiers checked once per binding of its free variables");
  printf("  deep_nest.p: %s\n", st);

  snprintf(path, sizeof path, "%swide_witness.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_2'"), "wide_witness",
        "70 existentials checked along their Skolem witnesses");
  printf("  wide_witness.p: %s\n", st);

  snprintf(path, sizeof path, "%swide_scope.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_2'"), "wide_scope",
        "a wide record checked miniscoped");
  printf("  wide_scope.p: %s\n", st);

  snprintf(path, sizeof path, "%sexact_five.p", d);
  run(path, 1, NULL, 0, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_5'") && !has("'fmb_$i_6'"), "exact_five",
        "a model of exactly five elements");
  printf("  exact_five.p: %s\n", st);
  run(path, 1, NULL, HOOK_PASS, st, sizeof st);
  check(strcmp(st, "Satisfiable") == 0 && has("'fmb_$i_5'") && !has("'fmb_$i_6'"), "pass_exact_five",
        "a non-monotone input passes no size by");
  printf("  exact_five.p, every size passed by: %s\n", st);

  snprintf(path, sizeof path, "%ssize2.p", d);
  run(path, 1, NULL, HOOK_CORRUPT, st, sizeof st);
  check(strcmp(st, "Satisfiable") != 0 && !has("FiniteModel"), "corrupt",
        "a model the check rejects is not claimed");
  printf("  size2.p, the found predicate tables negated: %s\n", st);

  // Arithmetic: the translation has a one-element model, the integers none.
  // Polymorphic and higher-order input: a model of the translation is none
  // of the problem.
  const char *nomodel[] = {"tests/atp/data/tfa/no_model_claim.p", "tests/atp/data/tf1/phantom.p",
                           "tests/atp/data/thf/bools_differ.p"};
  for (int k = 0; k < 3; k++) {
    run(nomodel[k], 1, NULL, 0, st, sizeof st);
    check(strcmp(st, "GaveUp") == 0 && !has("FiniteModel"), nomodel[k], "the lane gives up");
    printf("  %s: %s\n", nomodel[k] + strlen("tests/atp/data/"), st);
  }
  run(nomodel[0], 0, NULL, 0, st, sizeof st);
  check(strcmp(st, "CounterSatisfiable") != 0 && !has("FiniteModel"), "tfa", "no model, direct");
  printf("  tfa/no_model_claim.p, direct: %s\n", st);

  snprintf(path, sizeof path, "%ssize2.p", d);
  run(path, 1, "THVM_ATP_FMB=0", 0, st, sizeof st);
  check(strcmp(st, "GaveUp") == 0 && !has("FiniteModel"), "fmb_off", "THVM_ATP_FMB=0: the lane gives up");
  printf("  size2.p, THVM_ATP_FMB=0: %s\n", st);
  run(path, 0, NULL, 0, st, sizeof st);
  check(!has("FiniteModel"), "direct", "a direct run runs no builder");
  printf("  size2.p, direct: %s\n", st);

  // Pure-polarity high-arity predicate (> FMB_MAX_ARITY) is fixed to constant true
  // with zero SAT cells, allowing Sudoku-style output predicates (e.g. PUZ066+1).
  {
    char tp[128] = "/tmp/thvm_fmb_pure_XXXXXX";
    int fd = mkstemp(tp);
    if (fd >= 0) {
      const char *prob =
        "fof(a1, axiom, a != b).\n"
        "fof(a2, axiom, wide_p(a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b,"
        "a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b)).\n";
      (void)write(fd, prob, strlen(prob));
      close(fd);
      run(tp, 1, NULL, 0, st, sizeof st);
      check(strcmp(st, "Satisfiable") == 0 && has("predicate_wide_p"),
            "pure_high_arity", "pure high-arity predicate solved and printed universally");
      printf("  pure_high_arity: %s\n", st);
      unlink(tp);
    }
  }

  // Monotyped non-arithmetic TF0 under tag erasure is equisatisfiable, so FMB
  // reports Satisfiable/CounterSatisfiable while omitting the untyped FiniteModel block.
  {
    char tp[128] = "/tmp/thvm_fmb_tf0_XXXXXX";
    int fd = mkstemp(tp);
    if (fd >= 0) {
      const char *prob =
        "tff(s_t, type, s: $tType).\n"
        "tff(a_t, type, a: s).\n"
        "tff(b_t, type, b: s).\n"
        "tff(ax, axiom, a != b).\n";
      (void)write(fd, prob, strlen(prob));
      close(fd);
      run(tp, 1, NULL, 0, st, sizeof st);
      check(strcmp(st, "Satisfiable") == 0 && !has("FiniteModel"),
            "tf0_fmb", "monotyped TF0 reports Satisfiable without untyped FiniteModel");
      printf("  tf0_fmb: %s\n", st);
      unlink(tp);
    }
  }

  // Past the label range (200 thousand names): a problem whose records are
  // all true when every atom is (no negation, equality or conjecture) is
  // Satisfiable without a parse; one negated fact or a conjecture is not.
  for (int v = 0; v < 3; v++) {
    static const char *name[] = { "positive_wide", "negated_wide", "conjecture_wide" };
    char tp[128] = "/tmp/thvm_fmb_wide_XXXXXX";
    int fd = mkstemp(tp);
    FILE *f = (fd >= 0) ? fdopen(fd, "w") : NULL;
    if (f == NULL) {
      check(0, name[v], "temporary file");
      continue;
    }
    fprintf(f, "fof(rule, axiom, ! [X] : (r(X, c0) | ? [Y] : (r(Y, X) & q(Y)))).\n");
    for (int i = 0; i < 100000; i++) {
      fprintf(f, "fof(k%d, axiom, r(c%d, 'd %d')).\n", i, i, i);
    }
    if (v == 1) {
      fprintf(f, "fof(neg, axiom, ~ r(c0, c1)).\n");
    } else if (v == 2) {
      fprintf(f, "fof(goal, conjecture, q(c0)).\n");
    }
    fclose(f);
    run(tp, 0, NULL, 0, st, sizeof st);
    check((strcmp(st, "Satisfiable") == 0) == (v == 0), name[v],
          v == 0 ? "Satisfiable past the label range" : "not claimed");
    printf("  %s: %s\n", name[v], st);
    unlink(tp);
  }

  // The symmetry order: typed input's constants as declared (s0 .. s3),
  // untyped input's as the text first names them (s3 first).
  {
    char *text = strdup("tff(st, type, state: $tType).\n"
                        "tff(d0, type, s0: state).\ntff(d1, type, s1: state).\n"
                        "tff(d2, type, s2: state).\ntff(d3, type, s3: state).\n"
                        "tff(dp, type, p: state > $o).\n"
                        "tff(p3, axiom, p(s3)).\ntff(p2, axiom, ~ p(s2)).\n"
                        "tff(p1, axiom, p(s1)).\ntff(p0, axiom, ~ p(s0)).\n");
    free(tff_erase(text));
    pc_sym_reset();
    static const char *text_order[] = { "s3", "s2", "s1", "s0" };
    u32 lab[4];
    for (int i = 0; i < 4; i++) {
      lab[i] = pc_intern(text_order[i]);
    }
    static const int at[4] = { 2, 0, 3, 1 };   // sym[] holds s2, s0, s3, s1
    memset(&g_fmb, 0, sizeof g_fmb);
    g_fmb.nsym = 4u;
    g_fmb.sym = (FmbSym *)calloc(4, sizeof(FmbSym));
    for (int i = 0; i < 4; i++) {
      g_fmb.sym[at[i]].lab = lab[i];
    }
    for (int typed = 1; typed >= 0; typed--) {
      g_fmb_typed = typed;
      free(g_fmb.cord);
      g_fmb.cord = NULL;
      u32 n = 0u;
      const u32 *o = fmb_const_order(&n);
      char got[64] = "";
      for (u32 k = 0; o != NULL && k < n; k++) {
        snprintf(got + strlen(got), sizeof got - strlen(got), "%s ",
                 pc_sym[pc_ix_of(g_fmb.sym[o[k]].lab)]);
      }
      check(strcmp(got, typed ? "s0 s1 s2 s3 " : "s3 s2 s1 s0 ") == 0, "sym_order",
            typed ? "declaration order" : "first occurrence order");
      printf("  sym_order %s: %s\n", typed ? "typed" : "untyped", got);
    }
    g_fmb_typed = 0;
    // Untyped, with the facts next(s2, s3), next(s1, s2), next(s0, s1) in
    // that order: along them from s0, the constant no fact enters.
    g_fmb.sym = (FmbSym *)realloc(g_fmb.sym, 5u * sizeof(FmbSym));
    memset(&g_fmb.sym[4], 0, sizeof(FmbSym));
    g_fmb.sym[4].pred = 1u;
    g_fmb.sym[4].arity = 2u;
    g_fmb.nsym = 5u;
    // A fourth fact next(s0, s2) branches: the text order again.
    static u32 facts[48] = {
      2u, 3u, FMB_K_PRED, 4u, 0u, 1u, FMB_K_FUN | 256u, 0u, 0u, FMB_K_FUN | 256u, 2u, 1u,
      2u, 3u, FMB_K_PRED, 4u, 0u, 1u, FMB_K_FUN | 256u, 3u, 0u, FMB_K_FUN | 256u, 0u, 1u,
      2u, 3u, FMB_K_FUN | 256u, 1u, 0u, FMB_K_PRED, 4u, 0u, 1u, FMB_K_FUN | 256u, 3u, 1u,
      2u, 3u, FMB_K_PRED, 4u, 0u, 1u, FMB_K_FUN | 256u, 1u, 0u, FMB_K_FUN | 256u, 0u, 1u,
    };
    u64 facts_off[4] = { 0u, 12u, 24u, 36u };
    g_fmb.cl = facts;
    g_fmb.cl_off = facts_off;
    for (u32 nf = 3u; nf <= 4u; nf++) {
      g_fmb.ncl = nf;
      free(g_fmb.cord);
      g_fmb.cord = NULL;
      u32 n = 0u;
      const u32 *o = fmb_const_order(&n);
      char got[64] = "";
      for (u32 k = 0; o != NULL && k < n; k++) {
        snprintf(got + strlen(got), sizeof got - strlen(got), "%s ",
                 pc_sym[pc_ix_of(g_fmb.sym[o[k]].lab)]);
      }
      check(strcmp(got, nf == 3u ? "s0 s1 s2 s3 " : "s3 s2 s1 s0 ") == 0, "sym_order",
            nf == 3u ? "along a chain of ground binary facts" : "not along facts that branch");
      printf("  sym_order untyped with %u facts: %s\n", nf, got);
    }
    g_fmb.cl = NULL;
    g_fmb.cl_off = NULL;
    g_fmb.ncl = 0u;
    g_fmb_typed = 0;
    fmb_reset();
    pc_sym_reset();
  }

  // The climb numbers each inferred sort's constants on their own: p(a),
  // p(b) and q(c) put a and b in one sort and c in another.
  {
    memset(&g_fmb, 0, sizeof g_fmb);
    FmbSym sym[5];
    memset(sym, 0, sizeof sym);
    sym[0].pred = sym[1].pred = 1u;
    sym[0].arity = sym[1].arity = 1u;
    static u32 cl[24] = {
      1u, 2u, FMB_K_PRED, 0u, 0u, FMB_K_FUN, 2u, 0u,   // p(x) | a != x
      1u, 2u, FMB_K_PRED, 0u, 0u, FMB_K_FUN, 3u, 0u,   // p(x) | b != x
      1u, 2u, FMB_K_PRED, 1u, 0u, FMB_K_FUN, 4u, 0u,   // q(x) | c != x
    };
    u64 cl_off[3] = { 0u, 8u, 16u };
    g_fmb.sym = sym;
    g_fmb.nsym = 5u;
    g_fmb.cl = cl;
    g_fmb.cl_off = cl_off;
    g_fmb.ncl = 3u;
    u32 cord[3] = { 2u, 3u, 4u };
    int ok = fmb_const_chain(cord, 3u);
    check(ok && g_fmb.csort[0] == g_fmb.csort[1] && g_fmb.csort[0] != g_fmb.csort[2] &&
          g_fmb.cprev[0] == 0xFFFFFFFFu && g_fmb.cprev[1] == 0u && g_fmb.cprev[2] == 0xFFFFFFFFu &&
          g_fmb.csorts, "const_chain", "a and b chained, c on its own");
    printf("  const_chain: sorts %u %u %u, previous %d %d %d\n", g_fmb.csort[0], g_fmb.csort[1],
           g_fmb.csort[2], (int)g_fmb.cprev[0], (int)g_fmb.cprev[1], (int)g_fmb.cprev[2]);
    free(g_fmb.csort);
    free(g_fmb.cprev);
    memset(&g_fmb, 0, sizeof g_fmb);
  }

  // Multi-sorted growth: each monotonic sort of the core one larger, a
  // quarter larger after a cheap refutation, never past its bound.
  {
    static const struct { u32 jump, cap0; const char *want; } gc[] = {
      { 0u, FMB_MS_MAX_SIZE, "9,4 8,5 " },
      { 1u, FMB_MS_MAX_SIZE, "10,4 8,5 " },
      { 1u, 9u, "9,4 8,5 " },
    };
    for (u32 c = 0; c < 3u; c++) {
      memset(&g_fmb, 0, sizeof g_fmb);
      FmbMs *ms = (FmbMs *)calloc(1u, sizeof(FmbMs));
      ms->nsorts = ms->ndim = 2u;
      ms->mono[0] = ms->mono[1] = 1u;
      ms->cap[0] = gc[c].cap0;
      ms->cap[1] = FMB_MS_MAX_SIZE;
      u8 sz[2] = { 8u, 4u };
      u64 core[4] = { 3u, 0u, 0u, 0u };
      int ok = fmb_ms_grow(ms, sz, core, (int)gc[c].jump);
      char got[64] = "";
      for (u32 k = 0; k < ms->nseen; k++) {
        snprintf(got + strlen(got), sizeof got - strlen(got), "%u,%u ",
                 ms->seen[2u * k], ms->seen[2u * k + 1u]);
      }
      check(ok && strcmp(got, gc[c].want) == 0, "ms_grow", gc[c].want);
      printf("  ms_grow from 8,4%s, bound %u: %s\n", gc[c].jump ? " cheap" : "", gc[c].cap0, got);
      free(ms->q);
      free(ms->seen);
      free(ms->seen_h);
      free(ms);
    }
    memset(&g_fmb, 0, sizeof g_fmb);
  }

  // The size bound before fmb puts a record in negation normal form:
  // nested equivalences double at each level.
  {
    thvm_init();
    Term p = term_new_ctr(PC_LAB_BASE, NULL, 0), q = term_new_ctr(PC_LAB_BASE + 1, NULL, 0);
    Term f = fol_mk_iff(p, q);
    double small = fmb_nnf_size(f, FMB_NNF_MAX);
    for (int i = 0; i < 30; i++) {
      f = fol_mk_iff(p, f);
    }
    double deep = fmb_nnf_size(f, FMB_NNF_MAX);
    Term c = q;
    for (int i = 0; i < 200000; i++) {
      c = fol_mk_and(p, c);
    }
    double chain = fmb_nnf_size(c, FMB_NNF_MAX);
    check(small == 6.0 && deep == FMB_NNF_MAX && chain == 400001.0, "nnf_size",
          "31 nested equivalences past the bound, a long conjunction along its spine");
    printf("  nnf_size: one equivalence %.0f, 31 nested %.0f, 200000 conjunctions %.0f\n", small,
           deep, chain);
  }

  // Distributivity first fails on a five-element lattice. Requiring it
  // as a universal axiom should cut off every separating table.
  {
    LatSearch s = {.goal = {.node = {{1, 1, 2}, {0, 0, 4}, {0, 0, 1}, {0, 0, 2}, {1, 6, 7}},
                            .count = 5, .vars = 3, .lhs = 5, .rhs = 8}};
    LatSat p = {0};
    LatSearch square = {.goal = {.node = {{0, 0, 1}, {1, 0, 1}},
                                 .count = 2, .vars = 2, .lhs = 4, .rhs = 5}};
    square.ax[square.nax++] = s.goal;
    check(fmb_lat_prepare(&p, &square.goal, 4u) && fmb_lat_sat(&p, &square),
          "lattice_sat", "a four-element square satisfies distributivity");
    fmb_lat_release(&p);
    int prepared = fmb_lat_prepare(&p, &s.goal, 4u);
    printf("  lattice_sat: four elements, three incomparable generators, prepared %d\n", prepared);
    check(!prepared || !fmb_lat_sat(&p, &s), "lattice_sat",
          "four elements cannot support a three-element antichain");
    fmb_lat_release(&p);
    check(fmb_lat_prepare(&p, &s.goal, 5u), "lattice_sat", "prepare a five-element table");
    Cdcl *original = p.sat;
    double saved = g_cli_fe_deadline;
    g_cli_fe_deadline = 1.0;
    check(!fmb_lat_sat(&p, &s) && p.sat == original && !p.rounds,
          "lattice_sat", "the deadline retains the order constraints");
    g_cli_fe_deadline = saved;
    check(fmb_lat_sat(&p, &s) && p.sat == original && p.rounds == 1u,
          "lattice_sat", "resume and separate on five elements");
    fmb_lat_release(&p);
    u8 v[ALG_VARS + ALG_OPS] = {0};
    memcpy(v, s.witness, ALG_VARS);
    check(fmb_lat_diff(&s, &s.goal, v, 0u, 0u), "lattice_sat", "the named tuple separates");
    int valid = 1;
    for (u32 a = 0u; a < s.n; a++) {
      for (u32 b = 0u; b < s.n; b++) {
        for (u32 op = 0u; op < 2u; op++) {
          u8 (*f)[LAT_SAT_N] = s.table[op], (*g)[LAT_SAT_N] = s.table[1u - op];
          valid &= f[a][a] == a && f[a][b] == f[b][a] && f[a][g[a][b]] == a;
          for (u32 c = 0u; c < s.n; c++) {
            valid &= f[f[a][b]][c] == f[a][f[b][c]];
          }
        }
      }
    }
    check(valid, "lattice_sat", "the decoded operations form a lattice");
    s.ax[s.nax++] = s.goal;
    check(fmb_lat_prepare(&p, &s.goal, 5u) && !fmb_lat_sat(&p, &s) && p.rounds > 0u,
          "lattice_sat", "the universal identity excludes the witness");
    fmb_lat_release(&p);
  }

  // A chain admits a quotient that keeps its endpoints apart. The
  // five-element diamond has no proper nontrivial quotient.
  {
    LatSearch s = {.n = 3u, .down = {1, 3, 7}};
    for (u32 a = 0u; a < s.n; a++) {
      for (u32 b = 0u; b < s.n; b++) {
        s.table[0][a][b] = (u8)(a < b ? a : b);
        s.table[1][a][b] = (u8)(a < b ? b : a);
      }
    }
    check(fmb_lat_quotient(&s, 0u, 2u), "lattice_order", "the endpoints survive a collapse");
    s = (LatSearch){.n = 5u, .down = {1, 3, 5, 9, 31}};
    for (u32 a = 0u; a < s.n; a++) {
      for (u32 b = 0u; b < s.n; b++) {
        int ab = (s.down[b] & (1u << a)) != 0u;
        int ba = (s.down[a] & (1u << b)) != 0u;
        s.table[0][a][b] = (u8)(ab ? a : ba ? b : 0u);
        s.table[1][a][b] = (u8)(ab ? b : ba ? a : 4u);
      }
    }
    check(!fmb_lat_quotient(&s, 1u, 2u), "lattice_order", "every collapse identifies the atoms");
  }

  // Each conjunct depends on only one binder. The dual formula is
  // false on every assignment, even after the bounded first pass.
  {
    Term all = term_new_ctr(PC_LAB_TRUE, NULL, 0u);
    Term any = term_new_ctr(PC_LAB_FALSE, NULL, 0u);
    for (u32 i = 0u; i < 19u; i++) {
      Term xx[2] = {term_new_fvr(i), term_new_fvr(i)};
      Term eq = term_new_ctr(PC_LAB_EQ, xx, 2u);
      all = fol_mk_and(all, eq);
      any = fol_mk_or(any, fol_mk_not(eq));
    }
    for (u32 i = 0u; i < 19u; i++) {
      all = fol_mk_all(term_new_fvr(i), all);
      any = fol_mk_ex(term_new_fvr(i), any);
    }
    fmb_blocks_reset();
    double work = 0.0, mini = 0.0;
    int a = fmb_eval_original(all, 2u, &work, &mini);
    check(a == 1 && work <= 2000000 && mini > 0.0 && mini < 2000, "eval_split",
          "miniscoping finished the wide universal before the main budget");
    double prior = mini;
    int b = fmb_eval_original(any, 2u, &work, &mini);
    check(b == 0 && work <= 4000000 && mini > prior && !g_fmb.stopped, "eval_split",
          "a failed model stayed false when the dual was miniscoped");
    check(g_fmb.eval_pause == 0.0, "eval_split", "the next record has no inherited cutoff");
    work = mini = FMB_EVAL_BUDGET + 1.0;
    check(fmb_eval_original(all, 2u, &work, &mini) < 0, "eval_split",
          "exhausting both evaluation budgets refuses the claim");
    fmb_blocks_reset();
  }

  // Start one operation before the evaluator's periodic deadline check.
  {
    Term truth = term_new_ctr(PC_LAB_TRUE, NULL, 0u);
    Term both = fol_mk_and(truth, truth);
    double saved = g_cli_fe_deadline;
    g_cli_fe_deadline = 1.0;
    double work = 65535.0;
    check(fmb_eval_flat(truth, 1u, &work) < 0 && g_fmb.stopped, "eval_wall",
          "the flat evaluator stops on the polling tick");
    g_fmb.stopped = 0;
    work = 65534.0;
    check(fmb_eval_rec(both, 1u, &work, 0u) < 0 && work == 65536.0 && g_fmb.stopped,
          "eval_wall", "connective flattening polls before its first leaf");
    g_fmb.stopped = 0;
    work = 65535.0;
    check(fmb_eval_term(truth, 1u, &work) == 0xFFFFFFFFu && g_fmb.stopped,
          "eval_wall", "term evaluation polls at the same tick");
    g_fmb.stopped = 0;
    g_cli_fe_deadline = saved;
  }

  if (g_fails == 0) {
    printf("  ok    %d/%d\n", g_checks, g_checks);
    return 0;
  }
  printf("  FAIL  %d/%d\n", g_checks - g_fails, g_checks);
  return 1;
}
