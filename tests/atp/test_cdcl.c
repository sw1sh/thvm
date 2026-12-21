// test_cdcl.c -- the CDCL SAT solver (src/cdcl/): random 3-SAT near the
// threshold against brute force, models checked against every clause,
// pigeonhole formulas unsatisfiable, planted instances satisfiable,
// assumptions and clauses added between solves, the poll stop, and the
// learnt-clause cleanup on a long run.

#include "../../src/thvm.c"
#include "../test.h"

static u64 g_rng = 0x9E3779B97F4A7C15ull;
static u8 g_chrono;
static u8 g_reuse;

static Cdcl *new_solver(void) {
  Cdcl *s = cdcl_new();
  s->chrono = g_chrono;
  s->reuse = g_reuse;
  return s;
}

static u32 rnd(u32 n) {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 7;
  g_rng ^= g_rng << 17;
  return (u32)(g_rng % n);
}

// Clauses as flat literal lists, 0-terminated, DIMACS style (+v / -v).
static int sat_by_brute_force(const int *cl, int ncl, int k, int nv) {
  for (u32 a = 0; a < (1u << nv); a++) {
    int all = 1;
    for (int c = 0; c < ncl && all; c++) {
      int ok = 0;
      for (int j = 0; j < k; j++) {
        int l = cl[c * k + j];
        int v = (l > 0 ? l : -l) - 1;
        int val = (int)((a >> v) & 1u);
        if ((l > 0) == (val == 1)) {
          ok = 1;
        }
      }
      all = ok;
    }
    if (all) {
      return 1;
    }
  }
  return 0;
}

static CdclLit dimacs(int l) {
  return cdcl_lit((u32)((l > 0 ? l : -l) - 1), l < 0);
}

static int model_satisfies(const Cdcl *s, const int *cl, int ncl, int k) {
  for (int c = 0; c < ncl; c++) {
    int ok = 0;
    for (int j = 0; j < k; j++) {
      int l = cl[c * k + j];
      int v = (l > 0 ? l : -l) - 1;
      if ((l > 0) == (s->model[v] == 1)) {
        ok = 1;
      }
    }
    if (!ok) {
      return 0;
    }
  }
  return 1;
}

static Cdcl *load(const int *cl, int ncl, int k, int nv) {
  Cdcl *s = new_solver();
  for (int v = 0; v < nv; v++) {
    cdcl_new_var(s);
  }
  for (int c = 0; c < ncl; c++) {
    CdclLit l[8];
    for (int j = 0; j < k; j++) {
      l[j] = dimacs(cl[c * k + j]);
    }
    cdcl_add_clause(s, l, (u32)k);
  }
  return s;
}

static void test_random_3sat(void) {
  TEST_BEGIN("random 3-SAT near the threshold agrees with brute force");
  enum { NV = 14, NCL = 60, K = 3, RUNS = 400 };
  static int cl[NCL * K];
  int nsat = 0, nunsat = 0, agree = 0, models_ok = 0;
  for (int r = 0; r < RUNS; r++) {
    for (int c = 0; c < NCL; c++) {
      for (int j = 0; j < K; j++) {
        int v = (int)rnd(NV) + 1;
        cl[c * K + j] = rnd(2) ? v : -v;
      }
    }
    int want = sat_by_brute_force(cl, NCL, K, NV);
    Cdcl *s = load(cl, NCL, K, NV);
    int got = cdcl_solve(s, NULL, 0, 0);
    if (got == want) {
      agree++;
    }
    if (got == 1 && model_satisfies(s, cl, NCL, K)) {
      models_ok++;
    }
    if (want) {
      nsat++;
    } else {
      nunsat++;
    }
    cdcl_free(s);
  }
  CHECK_EQ(agree, RUNS);
  CHECK_EQ(models_ok, nsat);
  CHECK(nsat > 40 && nunsat > 40);
  printf("  random 3-SAT: %d sat, %d unsat, all agree with brute force\n", nsat, nunsat);
}

// Pigeonhole: n+1 pigeons in n holes.
static int pigeonhole(int n, u64 *conflicts) {
  Cdcl *s = new_solver();
  int np = n + 1;
  for (int v = 0; v < np * n; v++) {
    cdcl_new_var(s);
  }
  CdclLit l[64];
  for (int p = 0; p < np; p++) {
    for (int h = 0; h < n; h++) {
      l[h] = cdcl_lit((u32)(p * n + h), 0);
    }
    cdcl_add_clause(s, l, (u32)n);
  }
  for (int h = 0; h < n; h++) {
    for (int p = 0; p < np; p++) {
      for (int q = p + 1; q < np; q++) {
        l[0] = cdcl_lit((u32)(p * n + h), 1);
        l[1] = cdcl_lit((u32)(q * n + h), 1);
        cdcl_add_clause(s, l, 2u);
      }
    }
  }
  int r = cdcl_solve(s, NULL, 0, 0);
  *conflicts = s->conflicts;
  cdcl_free(s);
  return r;
}

static void test_pigeonhole(void) {
  TEST_BEGIN("pigeonhole formulas are unsatisfiable");
  for (int n = 2; n <= 8; n++) {
    u64 conf = 0;
    CHECK_EQ(pigeonhole(n, &conf), 0);
    printf("  PHP(%d,%d): unsatisfiable after %llu conflicts\n", n + 1, n,
           (unsigned long long)conf);
  }
}

// A planted 3-SAT instance at ratio 4.2 over 400 variables: every clause
// keeps a literal true under the hidden assignment.
static void test_planted(void) {
  TEST_BEGIN("planted 3-SAT instances are satisfiable, models check");
  enum { NV = 400, NCL = 1680, K = 3 };
  static int cl[NCL * K];
  static u8 hidden[NV];
  for (int r = 0; r < 5; r++) {
    for (int v = 0; v < NV; v++) {
      hidden[v] = (u8)rnd(2);
    }
    for (int c = 0; c < NCL; c++) {
      int ok;
      do {
        ok = 0;
        for (int j = 0; j < K; j++) {
          int v = (int)rnd(NV);
          int neg = (int)rnd(2);
          cl[c * K + j] = neg ? -(v + 1) : (v + 1);
          if (hidden[v] != (u8)neg) {
            ok = 1;
          }
        }
      } while (!ok);
    }
    Cdcl *s = load(cl, NCL, K, NV);
    CHECK_EQ(cdcl_solve(s, NULL, 0, 0), 1);
    CHECK(model_satisfies(s, cl, NCL, K));
    cdcl_free(s);
  }
}

static int g_polls = 0;
static int stop_after_two(void *arg) {
  (void)arg;
  return ++g_polls >= 2;
}

static void test_propagation_poll(void) {
  TEST_BEGIN("a long implication chain can stop and resume before the first decision");
  enum { NV = 150000 };
  Cdcl *s = new_solver();
  for (u32 v = 0u; v < NV; v++) {
    if (cdcl_new_var(s) != v) {
      CHECK(0);
      cdcl_free(s);
      return;
    }
    if (v > 0u) {
      CdclLit link[] = {cdcl_lit(v - 1u, 1), cdcl_lit(v, 0)};
      if (!cdcl_add_clause(s, link, 2u)) {
        CHECK(0);
        cdcl_free(s);
        return;
      }
    }
  }

  CdclLit a[] = {cdcl_lit(0u, 0), cdcl_lit(NV - 1u, 1)};
  g_polls = 0;
  s->poll = stop_after_two;
  CHECK_EQ(cdcl_solve(s, a, 1u, 0u), -1);
  CHECK_EQ(g_polls, 2);
  CHECK(s->ok && s->trail_n == 0u && s->propagations < NV);
  s->poll = NULL;
  CHECK_EQ(cdcl_solve(s, a, 2u, 0u), 0);
  CHECK(s->ok);
  CHECK_EQ(cdcl_solve(s, a, 1u, 0u), 1);
  CHECK(s->model[0] == 1 && s->model[NV - 1u] == 1);

  // The pending trail of a learned root unit survives cancellation.
  cdcl_enqueue(s, a[0], CDCL_NONE);
  g_polls = 0;
  s->poll = stop_after_two;
  CHECK_EQ(cdcl_solve(s, NULL, 0u, 0u), -1);
  CHECK_EQ(g_polls, 2);
  CHECK(s->ok && s->qhead > 0u && s->qhead < s->trail_n);
  s->poll = NULL;
  CHECK_EQ(cdcl_solve(s, NULL, 0u, 0u), 1);
  CHECK(s->model[NV - 1u] == 1);
  CHECK_EQ(cdcl_solve(s, a + 1, 1u, 0u), 0);
  cdcl_free(s);
}

static void test_incremental(void) {
  TEST_BEGIN("assumptions and clauses added between solves");
  Cdcl *s = new_solver();
  for (int v = 0; v < 4; v++) {
    cdcl_new_var(s);
  }
  // (a | b), (~a | c), activation g guards (~b | ~c)
  CdclLit c1[2] = { dimacs(1), dimacs(2) };
  CdclLit c2[2] = { dimacs(-1), dimacs(3) };
  CdclLit c3[3] = { dimacs(-2), dimacs(-3), dimacs(-4) };
  cdcl_add_clause(s, c1, 2);
  cdcl_add_clause(s, c2, 2);
  cdcl_add_clause(s, c3, 3);
  CdclLit g = dimacs(4);
  CHECK_EQ(cdcl_solve(s, &g, 1, 0), 1);
  CHECK(s->model[3] == 1);
  CHECK(!(s->model[1] == 1 && s->model[2] == 1));
  // a and b both forced: unsatisfiable under g, satisfiable without it
  CdclLit u1 = dimacs(1), u2 = dimacs(2);
  cdcl_add_clause(s, &u1, 1);
  cdcl_add_clause(s, &u2, 1);
  CHECK_EQ(cdcl_solve(s, &g, 1, 0), 0);
  CHECK(s->ok);
  CHECK_EQ(cdcl_solve(s, NULL, 0, 0), 1);
  CHECK(s->model[3] == 0);
  CdclLit ng = dimacs(-4);
  CdclLit both[2] = { g, g };
  cdcl_add_clause(s, &ng, 1);
  CHECK(cdcl_add_clause(s, both, 2) == 0);
  CHECK(!s->ok);
  CHECK_EQ(cdcl_solve(s, NULL, 0, 0), 0);
  cdcl_free(s);

  TEST_BEGIN("the poll callback stops a long search");
  {
    Cdcl *h = new_solver();
    int n = 11, np = 12;
    for (int v = 0; v < np * n; v++) {
      cdcl_new_var(h);
    }
    CdclLit l[64];
    for (int p = 0; p < np; p++) {
      for (int k = 0; k < n; k++) {
        l[k] = cdcl_lit((u32)(p * n + k), 0);
      }
      cdcl_add_clause(h, l, (u32)n);
    }
    for (int k = 0; k < n; k++) {
      for (int p = 0; p < np; p++) {
        for (int q = p + 1; q < np; q++) {
          l[0] = cdcl_lit((u32)(p * n + k), 1);
          l[1] = cdcl_lit((u32)(q * n + k), 1);
          cdcl_add_clause(h, l, 2u);
        }
      }
    }
    g_polls = 0;
    h->poll = stop_after_two;
    CHECK_EQ(cdcl_solve(h, NULL, 0, 0), -1);
    CHECK(h->ok);
    g_polls = -1000000;
    h->poll = NULL;
    CHECK_EQ(cdcl_solve(h, NULL, 0, 3000), -1);
    cdcl_free(h);
  }
}

// A hard random instance at the threshold runs many conflicts, so the
// learnt database is reduced and the arena compacted; the verdict must
// still match a second solve of the same clauses with a far larger
// learnt limit.
static void test_cleanup(void) {
  TEST_BEGIN("learnt-clause cleanup keeps the verdict");
  enum { NV = 150, NCL = 639, K = 3 };
  static int cl[NCL * K];
  int agree = 0, reduced = 0;
  for (int r = 0; r < 6; r++) {
    for (int c = 0; c < NCL; c++) {
      for (int j = 0; j < K; j++) {
        int v = (int)rnd(NV) + 1;
        cl[c * K + j] = rnd(2) ? v : -v;
      }
    }
    Cdcl *a = load(cl, NCL, K, NV);
    a->max_learnts = 300.0;
    int ra = cdcl_solve(a, NULL, 0, 0);
    if (a->max_learnts > 300.0) {
      reduced++;
    }
    if (ra == 1) {
      CHECK(model_satisfies(a, cl, NCL, K));
    }
    Cdcl *b = load(cl, NCL, K, NV);
    b->max_learnts = 1e9;
    int rb = cdcl_solve(b, NULL, 0, 0);
    if (ra == rb) {
      agree++;
    }
    cdcl_free(a);
    cdcl_free(b);
  }
  CHECK_EQ(agree, 6);
  CHECK(reduced > 0);
}

typedef struct {
  CdclLit lits[2];
  u32 n, count;
} ChronoProof;

static void chrono_learn(void *arg, const CdclLit *lits, u32 n) {
  ChronoProof *proof = arg;
  CHECK(n <= 2u);
  if (n <= 2u) {
    proof->n = n;
    memcpy(proof->lits, lits, n * sizeof(CdclLit));
  }
  proof->count++;
}

static void test_chrono_path(void) {
  TEST_BEGIN("long decision gaps choose the configured backtrack path");
  enum { FREE = 101, X = FREE + 1, Y = FREE + 2, A = FREE + 3 };
  const int unsat[] = {-X, Y, -X, -Y, X, Y, X, -Y};
  const int sat[] = {-A, -X, Y, -A, -X, -Y};
  for (int want = 0; want <= 1; want++) {
    const int *formula = want ? sat : unsat;
    int n = want ? 2 : 4, arity = want ? 3 : 2, nv = want ? A : Y;
    Cdcl *s = load(formula, n, arity, nv);
    cdcl_bump_var(s, X - 1u);
    for (u32 v = 0u; v < FREE; v++) {
      cdcl_bump_var(s, v);
      cdcl_bump_var(s, v);
    }
    s->phase[X - 1u] = 1u;
    ChronoProof proof = {0};
    s->learn = chrono_learn;
    s->learn_arg = &proof;
    CdclLit assumption = dimacs(A);
    int result = cdcl_solve(s, want ? &assumption : NULL, (u32)want, 8u);
    CHECK_EQ(result, want);
    CHECK_EQ(s->chronos, g_chrono);
    CHECK_EQ(proof.count, 1u);
    CHECK_EQ(proof.n, want ? 2u : 1u);
    CHECK_EQ(proof.lits[0], dimacs(-X));
    if (result == 1) {
      CHECK_EQ(proof.lits[1], dimacs(-A));
      CHECK(model_satisfies(s, formula, n, arity));
      CHECK_EQ(s->model[A - 1u], 1);
      CHECK_EQ(s->decisions, g_chrono ? FREE + 2u : 2u * FREE + 2u);
    }
    if (proof.n > 0u) {
      Cdcl *replay = load(formula, n, arity, nv);
      replay->chrono = 0u;
      for (u32 i = 0u; i < proof.n; i++) {
        replay->trail_lim[replay->nlevels++] = replay->trail_n;
        cdcl_enqueue(replay, proof.lits[i] ^ 1u, CDCL_NONE);
      }
      CHECK(cdcl_propagate(replay) != CDCL_NONE && !replay->oom);
      cdcl_cancel(replay, 0u);
      if (!want) {
        CHECK(!cdcl_add_clause(replay, proof.lits, proof.n) && !replay->ok && !replay->oom);
      }
      cdcl_free(replay);
    }
    printf("  %s fixture: %llu decisions, %llu conflicts, %llu chronological backtracks\n",
           want ? "SAT" : "UNSAT", (unsigned long long)s->decisions,
           (unsigned long long)s->conflicts, (unsigned long long)s->chronos);
    if (want) {
      assumption ^= 1u;
      CHECK_EQ(cdcl_solve(s, &assumption, 1u, 8u), 1);
      CHECK_EQ(s->model[A - 1u], 0);
    }
    cdcl_free(s);
  }
}

// Spread PHP(7,6) over 1500 additional free variables so backjumps
// cross many irrelevant decisions.
static void test_chrono_spread(void) {
  TEST_BEGIN("spread pigeonhole reaches UNSAT with the configured backtracking");
  enum { N = 6, NP = N + 1, NV = NP * N + 1500, STRIDE = NV / (NP * N), BUDGET = 50000 };
  Cdcl    *s = new_solver();
  CdclLit  lits[N];
  for (u32 v = 0u; v < NV; v++) {
    CHECK_EQ(cdcl_new_var(s), v);
  }
  for (u32 p = 0u; p < NP; p++) {
    for (u32 h = 0u; h < N; h++) {
      lits[h] = cdcl_lit((p * N + h) * STRIDE, 0);
    }
    CHECK(cdcl_add_clause(s, lits, N));
  }
  for (u32 h = 0u; h < N; h++) {
    for (u32 p = 0u; p < NP; p++) {
      for (u32 q = p + 1u; q < NP; q++) {
        lits[0] = cdcl_lit((p * N + h) * STRIDE, 1);
        lits[1] = cdcl_lit((q * N + h) * STRIDE, 1);
        CHECK(cdcl_add_clause(s, lits, 2u));
      }
    }
  }
  CHECK_EQ(cdcl_solve(s, NULL, 0u, BUDGET), 0);
  CHECK(!s->oom && !s->ok && s->nlevels == 0u);
  CHECK(s->conflicts > 0u && s->conflicts <= BUDGET);
  CHECK_EQ(s->chronos > 0u, g_chrono);
  printf("  spread PHP(7,6): %llu conflicts, %llu chronological backtracks\n",
         (unsigned long long)s->conflicts, (unsigned long long)s->chronos);
  cdcl_free(s);
}

static void test_chrono_planted(void) {
  TEST_BEGIN("deep planted 3-SAT checks the witness and every returned model");
  enum { NV = 3000, NCL = 9600, K = 3, BUDGET = 50000 };
  static int         cl[NCL * K];
  static signed char hidden[NV];
  Cdcl witness = {.model = hidden};
  for (int r = 0; r < 3; r++) {
    for (int v = 0; v < NV; v++) {
      hidden[v] = (signed char)rnd(2);
    }
    for (int c = 0; c < NCL; c++) {
      int ok;
      do {
        ok = 0;
        for (int j = 0; j < K; j++) {
          int v   = (int)rnd(NV);
          int neg = (int)rnd(2);
          cl[c * K + j] = neg ? -(v + 1) : v + 1;
          ok |= hidden[v] != neg;
        }
      } while (!ok);
    }
    CHECK(model_satisfies(&witness, cl, NCL, K));
    Cdcl *s      = load(cl, NCL, K, NV);
    int   result = cdcl_solve(s, NULL, 0u, BUDGET);
    CHECK_EQ(result, 1);
    CHECK(!s->oom && s->ok && s->nlevels == 0u && s->conflicts < BUDGET);
    CHECK(g_chrono || !s->chronos);
    CHECK(s->model != NULL);
    if (s->model != NULL) {
      int v = 0;
      while (v < NV && (u8)s->model[v] <= 1u) {
        v++;
      }
      CHECK_EQ(v, NV);
      CHECK(model_satisfies(s, cl, NCL, K));
    }
    cdcl_free(s);
  }
}

// Under G and decision D each pair forces X by resolution on Y. Branch
// first on D, then each X=false. The first Luby restart is reached
// immediately after the 100th learnt X, before it propagates.
static void test_restart_reuse(void) {
  TEST_BEGIN("bounded trail reuse preserves assumptions, learnt clauses and models");
  enum { G = 1, D = 2, N = 100, NV = 2 + 2 * N, K = 4 };
  int cl[2 * N * K];
  for (int i = 0; i < N; i++) {
    int x = 3 + i, y = x + N;
    int pair[] = {-G, -D, x, y, -G, -D, x, -y};
    memcpy(cl + 2 * K * i, pair, sizeof pair);
  }
  for (u8 arm = 0; arm < 3u; arm++) {
    u8 reuse = arm != 0u;
    Cdcl *s = load(cl, 2 * N, K, NV);
    s->reuse = reuse;
    s->phase[D - 1] = 1u;
    s->var_inc = 1e6;
    cdcl_bump_var(s, D - 1);
    s->var_inc = 1e4;
    for (u32 v = 2u; v < 2u + N; v++) {
      cdcl_bump_var(s, v);
    }
    s->var_inc = 1.0;
    CdclLit repeated[] = {dimacs(G), dimacs(G)};
    if (arm == 2u) {
      CHECK_EQ(cdcl_solve(s, repeated, 2u, N), -1);
      CHECK(s->ok && !s->oom && !s->nlevels && !s->trail_n);
      CHECK_EQ(s->conflicts, N);
      CHECK_EQ(s->restarts, 0u);
      CHECK_EQ(cdcl_solve(s, repeated, 2u, 32u), 1);
      CHECK(s->model && s->model[G - 1] && model_satisfies(s, cl, 2 * N, K));
      cdcl_free(s);
      continue;
    }
    int result = cdcl_solve(s, repeated, 2u, N + 1u);
    CHECK_EQ(result, 1);
    CHECK_EQ(s->conflicts, N);
    CHECK_EQ(s->restarts, 1u);
    CHECK_EQ(s->reuse_hits, reuse);
    CHECK_EQ(s->reuse_levels, reuse);
    CHECK_EQ(s->reuse_capped, 0u);
    CHECK_EQ(s->decisions, 2u * N + 2u - reuse);
    CHECK(s->ok && !s->oom && !s->nlevels && !s->trail_n);
    if (result == 1) {
      CHECK_EQ(s->model[G - 1], 1);
      CHECK_EQ(s->model[D - 1], 1);
      CHECK(model_satisfies(s, cl, 2 * N, K));
    }
    CdclLit as[] = {dimacs(G), dimacs(D), dimacs(-3)};
    CHECK_EQ(cdcl_solve(s, as, 3u, 32u), 0);
    CHECK(s->ok && !s->oom && !s->nlevels && s->final_n == 3u);
    for (u32 i = 0u; i < s->final_n; i++) {
      CHECK(s->final[i] == as[0] || s->final[i] == as[1] || s->final[i] == as[2]);
    }
    Cdcl *fresh = load(cl, 2 * N, K, NV);
    CHECK_EQ(cdcl_solve(fresh, s->final, s->final_n, 32u), 0);
    cdcl_free(fresh);
    as[0] ^= 1u;
    result = cdcl_solve(s, as, 3u, 32u);
    CHECK_EQ(result, 1);
    CHECK(!s->final_n && !s->nlevels);
    if (result == 1) {
      CHECK(!s->model[G - 1] && s->model[D - 1] && !s->model[2]);
      CHECK(model_satisfies(s, cl, 2 * N, K));
    }
    cdcl_free(s);
  }

  TEST_BEGIN("restart prefix stops at a tied decision and has a finite heap scan");
  Cdcl *s = new_solver();
  for (u32 i = 0; i < 4u; i++) {
    CHECK_EQ(cdcl_new_var(s), i);
  }
  cdcl_bump_var(s, 1u);
  // One assumption and two decisions. Only the first outranks variable 3.
  for (u32 i = 0; i < 3u; i++) {
    s->trail_lim[s->nlevels++] = s->trail_n;
    cdcl_enqueue(s, cdcl_lit(i, 0), CDCL_NONE);
    CHECK_EQ(cdcl_propagate(s), CDCL_NONE);
  }
  CHECK_EQ(cdcl_restart_level(s, 1u), 2u);
  cdcl_cancel(s, 2u);
  CHECK(s->assign[0] == 1 && s->assign[1] == 1 && s->assign[2] == -1);
  cdcl_cancel(s, 0u);
  CHECK_EQ(s->heap_n, 4u);
  cdcl_free(s);

  s = new_solver();
  for (u32 i = 0; i < CDCL_REUSE_LIMIT + 1u; i++) {
    CHECK_EQ(cdcl_new_var(s), i);
    s->trail_lim[s->nlevels++] = s->trail_n;
    cdcl_enqueue(s, cdcl_lit(i, 0), CDCL_NONE);
  }
  CHECK_EQ(cdcl_restart_level(s, 1u), 1u);
  CHECK_EQ(s->reuse_capped, 1u);
  cdcl_cancel(s, 0u);
  CHECK_EQ(s->heap_n, s->nvars);
  cdcl_free(s);
}

int main(int argc, char **argv) {
  g_reuse = argc == 2 && !strcmp(argv[1], "--reuse");
  for (u8 chrono = 0u; chrono < 2u; chrono++) {
    g_chrono = chrono;
    g_rng = 0x9E3779B97F4A7C15ull;
    printf("chronological backtracking %s\n", chrono ? "on" : "off");
    test_restart_reuse();
    test_chrono_path();
    test_random_3sat();
    test_pigeonhole();
    test_planted();
    test_incremental();
    test_propagation_poll();
    test_cleanup();
    test_chrono_spread();
    test_chrono_planted();
  }
  TEST_REPORT();
}
