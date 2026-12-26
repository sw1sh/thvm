// test_cdcl.c -- the CDCL SAT solver (src/cdcl/): random 3-SAT near the
// threshold against brute force, models checked against every clause,
// pigeonhole formulas unsatisfiable, planted instances satisfiable,
// assumptions and clauses added between solves, the poll stop, and the
// learnt-clause cleanup on a long run; the core read from a solver's log,
// and the preprocessed solves of src/cdcl/simp.c.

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

// Solve the clauses of cl that keep[] marks (every one: NULL) afresh.
static int solve_kept(const int *cl, int ncl, int k, int nv, const u8 *keep) {
  Cdcl *s = cdcl_new();
  for (int v = 0; v < nv; v++) {
    cdcl_new_var(s);
  }
  for (int c = 0; c < ncl; c++) {
    CdclLit l[8];
    for (int j = 0; j < k; j++) {
      l[j] = dimacs(cl[c * k + j]);
    }
    if (keep == NULL || keep[c]) {
      cdcl_add_clause(s, l, (u32)k);
    }
  }
  int r = cdcl_solve(s, NULL, 0u, 0u);
  cdcl_free(s);
  return r;
}

static void random_clauses(int *cl, int ncl, int k, int nv) {
  for (int i = 0; i < ncl * k; i++) {
    int v = (int)rnd((u32)nv) + 1;
    cl[i] = rnd(2) ? v : -v;
  }
}

static void test_log_core(void) {
  TEST_BEGIN("the log's core is unsatisfiable, across cleanups and root units");
  enum { NV = 150, NCL = 690, K = 3, RUNS = 6 };
  static int cl[NCL * K];
  int cores = 0, smaller = 0, reduced = 0;
  for (int r = 0; r < RUNS; r++) {
    random_clauses(cl, NCL, K, NV);
    Cdcl *s = cdcl_new();
    CHECK(cdcl_log_open(s));
    s->max_learnts = 300.0;
    for (int v = 0; v < NV; v++) {
      cdcl_new_var(s);
    }
    static u32 id[NCL];
    for (int c = 0; c < NCL; c++) {
      CdclLit l[K];
      for (int j = 0; j < K; j++) {
        l[j] = dimacs(cl[c * K + j]);
      }
      id[c] = s->log->nid;
      cdcl_add_clause(s, l, K);
      id[c] = (s->log->nid > id[c]) ? id[c] : CDCL_NONE;
    }
    int got = cdcl_solve(s, NULL, 0u, 0u);
    CHECK_EQ(got, solve_kept(cl, NCL, K, NV, NULL));
    reduced += s->max_learnts > 300.0;
    if (got == 0) {
      u8 *used = calloc(s->log->nid + 1u, 1u);
      static u8 keep[NCL];
      int n = 0;
      CHECK(cdcl_core(s, used));
      for (int c = 0; c < NCL; c++) {
        keep[c] = id[c] != CDCL_NONE && used[id[c]];
        n += keep[c];
      }
      CHECK_EQ(solve_kept(cl, NCL, K, NV, keep), 0);
      cores++;
      smaller += n < NCL;
      free(used);
    }
    cdcl_free(s);
  }
  CHECK(cores > 0 && smaller > 0 && reduced > 0);

  // Units before, between and after the clauses they shorten.
  const int units[] = {1, 1, -1, 2, -2, 3, -3, 4, 5, 5, -4, -4};
  Cdcl *s = cdcl_new();
  CHECK(cdcl_log_open(s));
  for (int v = 0; v < 5; v++) {
    cdcl_new_var(s);
  }
  for (int c = 0; c < 6; c++) {
    CdclLit l[2] = {dimacs(units[2 * c]), dimacs(units[2 * c + 1])};
    cdcl_add_clause(s, l, 2u);
  }
  CHECK(!s->ok);
  u8 used[16] = {0};
  CHECK(cdcl_core(s, used));
  CHECK(used[0] && used[1] && used[2] && used[3] && !used[4]);
  cdcl_free(s);
}

// The searches after the first one: from the first conflict on small random
// sets against brute force, and on sets that take many turns of the modes,
// with cleanups, restarts, reset phases and vivified clauses.
static void test_modes(void) {
  TEST_BEGIN("the focused and the stable mode keep verdicts, models and cores");
  enum { SMALL = 14, K = 3, RUNS = 2000, MOST = 72, NV = 190, NCL = 812, LONG = 8 };
  static int cl[NCL * K];
  int agree = 0, models = 0, nsat = 0;
  for (int r = 0; r < RUNS; r++) {
    int ncl = 30 + (int)rnd(MOST - 30);
    random_clauses(cl, ncl, K, SMALL);
    Cdcl *s = load(cl, ncl, K, SMALL);
    s->first = 0u;
    int got = cdcl_solve(s, NULL, 0u, 0u);
    agree += got == sat_by_brute_force(cl, ncl, K, SMALL);
    nsat += got == 1;
    models += got == 1 && model_satisfies(s, cl, ncl, K);
    u32 waiting = 0u;
    for (u32 v = 0; v < s->nvars; v++) {
      waiting += s->assign[v] < 0 && s->heap_pos[v] < 0;
    }
    CHECK(s->mode == CDCL_FIRST && waiting == 0u && s->nlevels == 0u);
    cdcl_free(s);
  }
  CHECK_EQ(agree, RUNS);
  CHECK_EQ(models, nsat);
  CHECK(nsat > 300 && RUNS - nsat > 300);

  u32 turns = 0u, resets = 0u, cleanups = 0u, vivified = 0u, subsumed = 0u, walks = 0u, shrunk = 0u;
  for (int r = 0; r < LONG; r++) {
    random_clauses(cl, NCL, K, NV);
    Cdcl *s = cdcl_new();
    CHECK(cdcl_log_open(s));
    s->first = 100u;
    s->probe_at = 200u;
    for (int v = 0; v < NV; v++) {
      cdcl_new_var(s);
    }
    static u32 id[NCL];
    for (int c = 0; c < NCL; c++) {
      CdclLit l[K] = {dimacs(cl[c * K]), dimacs(cl[c * K + 1]), dimacs(cl[c * K + 2])};
      id[c] = s->log->nid;
      cdcl_add_clause(s, l, K);
      id[c] = (s->log->nid > id[c]) ? id[c] : CDCL_NONE;
    }
    int got = cdcl_solve(s, NULL, 0u, 0u);
    CHECK(got >= 0);
    if (got == 1) {
      CHECK(model_satisfies(s, cl, NCL, K));
    } else {
      static u8 keep[NCL];
      u8 *used = calloc(s->log->nid + 1u, 1u);
      CHECK(cdcl_core(s, used));
      for (int c = 0; c < NCL; c++) {
        keep[c] = id[c] != CDCL_NONE && used[id[c]];
      }
      CHECK_EQ(solve_kept(cl, NCL, K, NV, keep), 0);
      free(used);
    }
    turns += s->switches;
    resets += (u32)s->rephased;
    cleanups += (u32)s->reductions;
    vivified += (u32)s->vivified;
    subsumed += (u32)s->subsumed;
    walks += (u32)s->walks;
    shrunk += (u32)s->shrunk;
    printf("  %d: %llu conflicts, %u switches, %llu cleanups, %llu restarts, tiers %u and %u, "
           "%llu of %llu vivified, %llu subsumed, %llu of %llu walks, %llu shrunk\n", got,
           (unsigned long long)s->conflicts, s->switches, (unsigned long long)s->reductions,
           (unsigned long long)s->restarts, s->tier1, s->tier2,
           (unsigned long long)s->vivified, (unsigned long long)s->vivify_tried,
           (unsigned long long)s->subsumed, (unsigned long long)s->walked,
           (unsigned long long)s->walks, (unsigned long long)s->shrunk);
    cdcl_free(s);
  }
  CHECK(turns > 2u * LONG && resets > 0u && cleanups > LONG && vivified > 0u && subsumed > 0u && walks > 0u && shrunk > 0u);
}

// Clauses of cl that the saved values leave open.
static int phases_open(const Cdcl *s, const int *cl, int ncl, int k) {
  int open = 0;
  for (int c = 0; c < ncl; c++) {
    int holds = 0;
    for (int i = 0; i < k; i++) {
      int x = cl[c * k + i];
      holds |= s->phase[abs(x) - 1] == (x > 0);
    }
    open += !holds;
  }
  return open;
}

// Local search on sets with a model, some of whose variables units fix: it
// never saves worse values than those it was given, leaves the solver at the
// root, and mostly finds a model.
static void test_walk(void) {
  TEST_BEGIN("local search saves the best values it met");
  enum { K = 3, NV = 300, NCL = 1080, RUNS = 40 };
  static int cl[(NCL + 5) * K];
  int found = 0, better = 0;
  for (int r = 0; r < RUNS; r++) {
    u8 hidden[NV];
    for (int v = 0; v < NV; v++) {
      hidden[v] = (u8)rnd(2);
    }
    for (int c = 0; c < NCL; c++) {
      int holds = 0;
      while (!holds) {
        random_clauses(cl + c * K, 1, K, NV);
        for (int i = 0; i < K; i++) {
          int x = cl[c * K + i];
          holds |= hidden[abs(x) - 1] == (x > 0);
        }
      }
    }
    for (int c = NCL; c < NCL + 5; c++) {
      int v = (int)rnd(NV);
      cl[c * K] = cl[c * K + 1] = cl[c * K + 2] = hidden[v] ? v + 1 : -(v + 1);
    }
    Cdcl *s = load(cl, NCL + 5, K, NV);
    s->mode = r % 2 ? CDCL_FOCUSED : CDCL_STABLE;
    for (int v = 0; v < NV; v++) {
      s->phase[v] = (u8)rnd(2);
    }
    int before = phases_open(s, cl, NCL + 5, K);
    cdcl_walk(s);
    int after = phases_open(s, cl, NCL + 5, K);
    CHECK(after <= before && s->nlevels == 0u && s->qhead == s->trail_n && !s->probing);
    CHECK((s->walked == 0u) == (after == before) && s->walks == 1u);
    better += after < before;
    found += after == 0;
    s->mode = CDCL_FIRST;
    CHECK_EQ(cdcl_solve(s, NULL, 0u, 0u), 1);
    CHECK(model_satisfies(s, cl, NCL + 5, K));
    cdcl_free(s);
  }
  printf("  %d of %d walks found a model\n", found, RUNS);
  CHECK(found > RUNS / 2 && better == RUNS);
}

static CdclSimp *simp_load(const int *cl, int ncl, int k, int nv) {
  CdclSimp *p = cdcl_simp_new((u32)nv);
  for (int c = 0; c < ncl; c++) {
    CdclLit l[8];
    for (int j = 0; j < k; j++) {
      l[j] = dimacs(cl[c * k + j]);
    }
    CHECK(cdcl_simp_add(p, l, (u32)k));
  }
  return p;
}

static void test_simp_random(void) {
  TEST_BEGIN("preprocessed clauses keep the verdict, their models and their cores");
  enum { NV = 12, K = 3, RUNS = 3000, MOST = 60 };
  static int cl[MOST * K];
  int agree = 0, models = 0, nsat = 0, cores = 0, whole = 0;
  for (int r = 0; r < RUNS; r++) {
    int ncl = 20 + (int)rnd(MOST - 20);
    random_clauses(cl, ncl, K, NV);
    int want = sat_by_brute_force(cl, ncl, K, NV);
    CdclSimp *p = simp_load(cl, ncl, K, NV);
    p->most = (r & 1) ? 0u : CDCL_SIMP_BOUND;
    int got = cdcl_simp(p, 0u);
    agree += got == want;
    whole += p->sat == NULL || p->sat->nvars == 0u;
    if (got == 1) {
      Cdcl view = {.model = p->model};
      nsat++;
      models += model_satisfies(&view, cl, ncl, K);
    } else if (got == 0) {
      cores += p->core != NULL && solve_kept(cl, ncl, K, NV, p->core) == 0;
    }
    cdcl_simp_free(p);
  }
  CHECK_EQ(agree, RUNS);
  CHECK_EQ(models, nsat);
  CHECK_EQ(cores, RUNS - nsat);
  CHECK(nsat > 300 && RUNS - nsat > 300 && whole > 0 && whole < RUNS);
  printf("  %d satisfiable, %d unsatisfiable, %d decided by the preprocessing\n", nsat, RUNS - nsat, whole);
}

// Variable x as the conjunction of the n literals a, in clauses of k.
static int conjunction(int *cl, int k, int x, const int *a, int n) {
  for (int c = 0; c <= n; c++) {
    for (int j = 0; j < k; j++) {
      cl[c * k + j] = (c < n) ? (j ? a[c] : -x) : (j && j <= n) ? -a[j - 1] : x;
    }
  }
  return n + 1;
}

static void test_simp_gates(void) {
  TEST_BEGIN("a defined variable is resolved on its definition");
  enum { NV = 12, FREE = 7, K = 4, RUNS = 3000, MOST = 60 };
  static int cl[(MOST + 5 * K) * K];
  int a[3] = {1, -2, 3};
  int n = conjunction(cl, K, 4, a, 3);
  int more[2 * K] = {4, 5, 5, 5, -4, 6, 6, 6};
  memcpy(cl + n * K, more, sizeof more);
  for (int flip = 0; flip < 2; flip++) {
    CdclSimp *p = simp_load(cl, n + 2, K, 6);
    CHECK(cdcl_simp_gate(p, 3u));
    for (int c = 0; c < n + 2; c++) {
      CHECK_EQ(p->rec[c].gate, c < n);
    }
    for (u32 l = 0; l < 12u; l++) {
      CHECK_EQ(p->mark[l], 0u);
    }
    cdcl_simp_free(p);
    p = simp_load(cl + K, n + 1, K, 6);
    CHECK(!cdcl_simp_gate(p, 3u));
    CHECK_EQ(p->rec[0].gate + p->rec[1].gate + p->rec[2].gate, 0);
    cdcl_simp_free(p);
    for (int i = 0; i < (n + 2) * K; i++) {
      cl[i] = (abs(cl[i]) == 4) ? -cl[i] : cl[i];
    }
  }
  int agree = 0, models = 0, nsat = 0, cores = 0;
  for (int r = 0; r < RUNS; r++) {
    int ncl = 0;
    for (int x = FREE + 1; x <= NV; x++) {
      int k = 1 + (int)rnd(3u), sign = rnd(2u) ? 1 : -1;
      for (int j = 0; j < k; j++) {
        a[j] = (1 + (int)rnd((u32)x - 1u)) * (rnd(2u) ? 1 : -1);
      }
      ncl += conjunction(cl + ncl * K, K, sign * x, a, k);
    }
    int others = 10 + (int)rnd(MOST - 30);
    for (int c = 0; c < others; c++, ncl++) {
      for (int j = 0; j < K; j++) {
        cl[ncl * K + j] = (j == 3) ? cl[ncl * K] : (1 + (int)rnd(NV)) * (rnd(2u) ? 1 : -1);
      }
    }
    int want = sat_by_brute_force(cl, ncl, K, NV);
    CdclSimp *p = simp_load(cl, ncl, K, NV);
    p->most = (r & 1) ? 0u : CDCL_SIMP_BOUND;
    int got = cdcl_simp(p, 0u);
    agree += got == want;
    if (got == 1) {
      Cdcl view = {.model = p->model};
      nsat++;
      models += model_satisfies(&view, cl, ncl, K);
    } else if (got == 0) {
      cores += p->core != NULL && solve_kept(cl, ncl, K, NV, p->core) == 0;
    }
    cdcl_simp_free(p);
  }
  CHECK_EQ(agree, RUNS);
  CHECK_EQ(models, nsat);
  CHECK_EQ(cores, RUNS - nsat);
  CHECK(nsat > 300 && RUNS - nsat > 300);
}

// Two copies of a circuit over the same inputs, the second with the inputs of
// each gate in another order and one of them twice: their last outputs are
// equal by congruence alone, so that they differ is refuted without a search.
static void test_congruence(void) {
  TEST_BEGIN("copies of a circuit are merged, with a core");
  enum { IN = 12, G = 60, K = 4, RUNS = 60, MOST = (2 * G * K + 40) };
  static int cl[MOST * K];
  int alone = 0, cores = 0, merged = 0;
  for (int r = 0; r < RUNS; r++) {
    int n = 0;
    for (int g = 0; g < G; g++) {
      int a[2][3], k = 2 + (int)rnd(2u), from = (g + IN < 14) ? 0 : g + IN - 14, sign = rnd(2u) ? 1 : -1;
      for (int j = 0; j < k; j++) {
        int x = from + (int)rnd((u32)(IN + g - from));
        for (int i = 0; i < j; i++) {
          if (abs(a[0][i]) - 1 == x) {
            x = from + (x + 1 - from) % (IN + g - from);
            i = -1;
          }
        }
        a[0][j] = (x + 1) * (rnd(2u) ? 1 : -1);
        a[1][k - 1 - j] = (x < IN) ? a[0][j] : a[0][j] + (a[0][j] > 0 ? G : -G);
      }
      if (k == 2) {
        a[1][2] = a[1][0];
      }
      n += conjunction(cl + n * K, K, sign * (IN + g + 1), a[0], k);
      n += conjunction(cl + n * K, K, sign * (IN + G + g + 1), a[1], 3);
    }
    int circuit = n;
    for (int c = 0; c < 2; c++, n++) {
      for (int j = 0; j < K; j++) {
        cl[n * K + j] = (j ? IN + 2 * G : IN + G) * (c ? 1 : -1);
      }
    }
    for (int c = 0; c < 20; c++, n++) {
      for (int j = 0; j < K; j++) {
        cl[n * K + j] = IN + 2 * G + 1 + (int)rnd(20);
      }
    }
    int nv = IN + 2 * G + 20;
    CdclSimp *p = simp_load(cl, n, K, nv);
    CHECK_EQ(cdcl_simp(p, 0u), 0);
    alone += p->sat == NULL && p->nrec > p->ngiven;
    merged += (int)p->merged;
    cores += p->core != NULL && solve_kept(cl, n, K, nv, p->core) == 0;
    for (int c = circuit + 2; p->core != NULL && c < n; c++) {
      CHECK(!p->core[c]);
    }
    cdcl_simp_free(p);
  }
  printf("  %d of %d refuted before a search, %d variables merged\n", alone, RUNS, merged);
  CHECK_EQ(alone, RUNS);
  CHECK_EQ(cores, RUNS);
  CHECK(merged > RUNS * G / 2);

  TEST_BEGIN("merged variables keep the verdict, the models and the cores");
  enum { NV = 14, FREE = 5, SMALL = 2000 };
  int agree = 0, models = 0, nsat = 0, few = 0;
  cores = merged = 0;
  for (int r = 0; r < SMALL; r++) {
    int n = 0, a[3];
    for (int x = FREE + 1; x <= NV; x++) {
      int k = 1 + (int)rnd(3u), sign = rnd(2u) ? 1 : -1, near = rnd(4u) > 0u;
      for (int j = 0; j < k; j++) {
        a[j] = (1 + (int)rnd(near ? 3u : (u32)x - 1u)) * (rnd(4u) ? 1 : -1);
      }
      n += conjunction(cl + n * K, K, sign * x, a, k);
    }
    for (int c = 12 + (int)rnd(28u); c > 0; c--, n++) {
      for (int j = 0; j < K; j++) {
        cl[n * K + j] = (j == 3) ? cl[n * K] : (1 + (int)rnd(NV)) * (rnd(2u) ? 1 : -1);
      }
    }
    int want = sat_by_brute_force(cl, n, K, NV);
    CdclSimp *p = simp_load(cl, n, K, NV);
    p->most = (r & 1) ? 0u : CDCL_SIMP_BOUND;
    int got = cdcl_simp(p, 0u);
    agree += got == want;
    merged += (int)p->merged;
    few += p->merged > 0u;
    if (got == 1) {
      Cdcl view = {.model = p->model};
      nsat++;
      models += model_satisfies(&view, cl, n, K);
    } else if (got == 0) {
      cores += p->core != NULL && solve_kept(cl, n, K, NV, p->core) == 0;
    }
    cdcl_simp_free(p);
  }
  printf("  %d satisfiable of %d, %d with %d variables merged\n", nsat, SMALL, few, merged);
  CHECK_EQ(agree, SMALL);
  CHECK_EQ(models, nsat);
  CHECK_EQ(cores, SMALL - nsat);
  CHECK(nsat > 200 && SMALL - nsat > 200 && few > SMALL / 2);
}

// At most one of n variables, pairwise, and under guards that make the
// clauses longer: fewer clauses with new variables, the same models, and cores
// that name only the clauses replaced.
static void test_factor(void) {
  TEST_BEGIN("new variables shorten pairwise exclusions");
  enum { N = 9, NV = 14, K = 4, RUNS = 1500, MOST = N * (N - 1) / 2 + 60 };
  static int cl[MOST * K];
  int agree = 0, models = 0, nsat = 0, cores = 0, added = 0, fewer = 0, exact = 0, unsat = 0;
  for (int r = 0; r < RUNS; r++) {
    int n = 0, guard = (r % 3) ? N + r % 3 : 0;
    for (int i = 1; i <= N; i++) {
      for (int j = i + 1; j <= N; j++, n++) {
        int c[K] = {-i, -j, guard ? guard : -i, guard ? guard : -j};
        memcpy(cl + n * K, c, sizeof c);
      }
    }
    int pairs = n;
    for (int c = 4 + (int)rnd(40u); c > 0; c--, n++) {
      for (int j = 0; j < K; j++) {
        cl[n * K + j] = (j == 3) ? cl[n * K] : (1 + (int)rnd(NV)) * (rnd(4u) ? 1 : -1);
      }
    }
    int want = sat_by_brute_force(cl, n, K, NV);
    CdclSimp *p = simp_load(cl, n, K, NV);
    if (r & 1) {
      int live = 0;
      CHECK(cdcl_factor(p));
      for (u32 i = 0; i < p->nrec; i++) {
        live += !p->rec[i].dead;
        CHECK(p->rec[i].gate == 0u);
      }
      for (u32 l = 0; l < 2u * p->nvars; l++) {
        CHECK_EQ(p->mark[l], 0u);
      }
      fewer += live < n;
    }
    int got = cdcl_simp(p, 0u);
    agree += got == want;
    added += (int)p->factored;
    if (got == 1) {
      Cdcl view = {.model = p->model};
      nsat++;
      models += model_satisfies(&view, cl, n, K);
    } else if (got == 0) {
      int of = 0;
      cores += p->core != NULL && solve_kept(cl, n, K, NV, p->core) == 0;
      for (int c = 0; p->core != NULL && c < pairs; c++) {
        of += p->core[c];
      }
      exact += of < pairs;
      unsat++;
    }
    cdcl_simp_free(p);
  }
  printf("  %d satisfiable of %d, %d new variables, %d cores without some exclusion\n", nsat, RUNS, added, exact);
  CHECK_EQ(agree, RUNS);
  CHECK_EQ(models, nsat);
  CHECK_EQ(cores, unsat);
  CHECK(nsat > 100 && unsat > 100 && added > RUNS && fewer == RUNS / 2 && exact > unsat / 2);
}

// Parity constraints x + y = z over a ring: each takes four clauses, and
// elimination alone folds long chains of them.
static int parity_ring(int *cl, int n, int odd) {
  int c = 0;
  for (int i = 0; i < n; i++) {
    int x = i + 1, z = (i + 1) % n + 1, y = n + i + 1;
    int s[4][3] = {{-x, -y, -z}, {x, y, -z}, {x, -y, z}, {-x, y, z}};
    memcpy(cl + 3 * c, s, sizeof s);
    c += 4;
    int bit = (odd && i == 0) ? y : -y;
    cl[3 * c] = cl[3 * c + 1] = cl[3 * c + 2] = bit;
    c++;
  }
  return c;
}

static void test_simp_structure(void) {
  TEST_BEGIN("elimination folds parity rings, and the core leaves out other clauses");
  enum { N = 400 };
  static int cl[(5 * N + 200) * 3];
  for (int odd = 0; odd < 2; odd++) {
    int n = parity_ring(cl, N, odd), nv = 2 * N + 20;
    for (int i = 0; i < 200; i++, n++) {
      for (int j = 0; j < 3; j++) {
        cl[3 * n + j] = 2 * N + 1 + (int)rnd(20);
      }
    }
    CdclSimp *p = simp_load(cl, n, 3, nv);
    CHECK_EQ(cdcl_simp(p, 0u), !odd);
    CHECK(p->sat == NULL || p->sat->nvars == 0u);
    if (odd) {
      CHECK(p->core != NULL);
      for (int c = 5 * N; p->core != NULL && c < n; c++) {
        CHECK(!p->core[c]);
      }
      CHECK(p->core != NULL && solve_kept(cl, n, 3, nv, p->core) == 0);
    } else {
      Cdcl view = {.model = p->model};
      CHECK(model_satisfies(&view, cl, n, 3));
    }
    cdcl_simp_free(p);
  }

  TEST_BEGIN("hard instances: preprocessed and plain solves agree, a stopped one resumes");
  enum { NV = 150, NCL = 639, K = 3 };
  static int hard[NCL * K];
  for (int r = 0; r < 4; r++) {
    random_clauses(hard, NCL, K, NV);
    int want = solve_kept(hard, NCL, K, NV, NULL);
    CdclSimp *p = simp_load(hard, NCL, K, NV);
    int got = -1, calls = 0;
    while (got < 0 && calls++ < 100000) {
      got = cdcl_simp(p, 50u);
    }
    CHECK_EQ(got, want);
    if (got == 1) {
      Cdcl view = {.model = p->model};
      CHECK(model_satisfies(&view, hard, NCL, K));
    } else {
      CHECK(p->core != NULL && solve_kept(hard, NCL, K, NV, p->core) == 0);
    }
    cdcl_simp_free(p);
  }
}

// PHP(np, n) guarded by variable 0 in s, free variables beside it.
static void guarded_pigeons(Cdcl *s, u32 n, u32 np) {
  CdclLit l[16];
  for (u32 v = 0; v < 2u + np * n; v++) {
    cdcl_new_var(s);
  }
  for (u32 p = 0; p < np; p++) {
    for (u32 h = 0; h < n; h++) {
      l[h] = cdcl_lit(2u + p * n + h, 0);
    }
    l[n] = cdcl_lit(0u, 1);
    cdcl_add_clause(s, l, n + 1u);
  }
  for (u32 h = 0; h < n; h++) {
    for (u32 p = 0; p < np; p++) {
      for (u32 q = p + 1u; q < np; q++) {
        l[0] = cdcl_lit(2u + p * n + h, 1);
        l[1] = cdcl_lit(2u + q * n + h, 1);
        cdcl_add_clause(s, l, 2u);
      }
    }
  }
}

static void test_solve_simp(void) {
  TEST_BEGIN("a solve taken over by the preprocessing answers as cdcl_solve");
  Cdcl *s = new_solver();
  guarded_pigeons(s, 8u, 9u);
  CdclLit as[2] = {cdcl_lit(1u, 0), cdcl_lit(0u, 0)};
  CHECK_EQ(cdcl_solve_simp(s, as, 2u, 0u), 0);
  CHECK(s->conflicts > CDCL_PLAIN);
  CHECK(s->ok);
  CHECK_EQ(s->final_n, 1u);
  CHECK_EQ(s->final[0], as[1]);
  as[1] ^= 1u;
  CHECK_EQ(cdcl_solve_simp(s, as, 2u, 0u), 1);
  CHECK(s->model[0] == 0 && s->model[1] == 1);
  as[1] ^= 1u;
  cdcl_add_clause(s, &as[1], 1u);
  CHECK_EQ(cdcl_solve_simp(s, as, 1u, 0u), 0);
  CHECK(!s->ok && s->final_n == 0u);
  cdcl_free(s);

  s = new_solver();
  guarded_pigeons(s, 10u, 11u);
  as[1] = cdcl_lit(0u, 0);
  CHECK_EQ(cdcl_solve_simp(s, as, 2u, CDCL_PLAIN + 100u), -1);
  CHECK(s->ok && !s->oom);
  g_polls = 0;
  s->poll = stop_after_two;
  CHECK_EQ(cdcl_solve_simp(s, as, 2u, 0u), -1);
  CHECK_EQ(g_polls, 2);
  cdcl_free(s);
}

int main(int argc, char **argv) {
  g_reuse = argc == 2 && !strcmp(argv[1], "--reuse");
  test_log_core();
  test_modes();
  test_walk();
  test_simp_random();
  test_simp_gates();
  test_congruence();
  test_factor();
  test_simp_structure();
  test_solve_simp();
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
