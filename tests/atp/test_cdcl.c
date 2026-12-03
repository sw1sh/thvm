// test_cdcl.c -- the CDCL SAT solver (src/cdcl/): random 3-SAT near the
// threshold against brute force, models checked against every clause,
// pigeonhole formulas unsatisfiable, planted instances satisfiable,
// assumptions and clauses added between solves, the poll stop, and the
// learnt-clause cleanup on a long run.

#include "../../src/thvm.c"
#include "../test.h"

static u64 g_rng = 0x9E3779B97F4A7C15ull;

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
  Cdcl *s = cdcl_new();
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
  Cdcl *s = cdcl_new();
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

static void test_incremental(void) {
  TEST_BEGIN("assumptions and clauses added between solves");
  Cdcl *s = cdcl_new();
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
    Cdcl *h = cdcl_new();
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

int main(void) {
  test_random_3sat();
  test_pigeonhole();
  test_planted();
  test_incremental();
  test_cleanup();
  TEST_REPORT();
}
