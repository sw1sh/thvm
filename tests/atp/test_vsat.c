// test_vsat.c -- Vampire 5.0.1's AVATAR SAT stack (src/vsat/): MiniSat's
// decision order on fresh variables, the model minimizer, and replays of
// the SAT clause streams of Vampire runs, whose every model must come out
// as Vampire's.  A stream (tools/vampire_align/avatar_replay.py) has lines
// "n" (amm=off: no minimizer), "v N" (vars 1..N exist), "u L" (literal L's level names a component),
// "c L1 L2 ..." (a SAT clause) and "m P | M" (Vampire's recomputeModel:
// the levels it selected and dropped). "p L" suggests literal L as the
// next phase. Entries are ';' or newline separated. Extra
// stream files on the command line are replayed too.

#include "../../src/thvm.c"
#include "../test.h"

// Fresh vars all have activity 0, so MiniSat's heap pops vars 1, 4, 3, 2
// (Vampire's numbering): deciding 1, 4 and 3 false forces 2 true, and the
// minimizer keeps 2 alone.  Vampire's SYO678-1 run selects 2 first.
static void test_decision_order(void) {
  TEST_BEGIN("vsat/decision-order");
  Vsat *s = vsat_new();
  vsat_ensure_vars(s, 4u);
  i32 cl[4] = { 1, 2, 3, 4 };
  vsat_add_clause(s, cl, 4u);
  CHECK_EQ(vsat_solve(s), 1);
  CHECK_EQ(vsat_value(s, 2u), 1);
  CHECK_EQ(vsat_value(s, 1u), 2);
  CHECK_EQ(vsat_value(s, 3u), 2);
  CHECK_EQ(vsat_value(s, 4u), 2);
  vsat_free(s);
  s = vsat_new();
  s->amm = 0u;
  vsat_ensure_vars(s, 4u);
  vsat_add_clause(s, cl, 4u);
  CHECK_EQ(vsat_solve(s), 1);
  CHECK_EQ(vsat_value(s, 1u), 0);
  CHECK_EQ(vsat_value(s, 2u), 1);
  CHECK_EQ(vsat_value(s, 3u), 0);
  vsat_free(s);
}

// Six ground negative components named ~1..~6: every var decides false,
// and the minimizer keeps var 1, the first of six equal counts.
static void test_negative_names(void) {
  TEST_BEGIN("vsat/negative-names");
  Vsat *s = vsat_new();
  vsat_ensure_vars(s, 6u);
  i32 cl[6] = { -1, -2, -3, -4, -5, -6 };
  vsat_add_clause(s, cl, 6u);
  CHECK_EQ(vsat_solve(s), 1);
  CHECK_EQ(vsat_value(s, 1u), 0);
  for (u32 v = 2; v <= 6u; v++) {
    CHECK_EQ(vsat_value(s, v), 2);
  }
  i32 taut[3] = { 2, -3, -2 };
  vsat_add_clause(s, taut, 3u);
  CHECK_EQ(s->n_scl, 1u);
  i32 u1 = 1, u2 = -1;
  vsat_add_clause(s, &u1, 1u);
  CHECK_EQ(vsat_solve(s), 1);
  CHECK_EQ(vsat_value(s, 1u), 1);
  vsat_add_clause(s, &u2, 1u);
  CHECK_EQ(vsat_solve(s), 0);
  vsat_free(s);
}

static u32 level_of(int lit) {
  return (lit > 0) ? 2u * (u32)(lit - 1) : 2u * (u32)(-lit - 1) + 1u;
}

static void level_text(char *buf, size_t cap, u32 level) {
  size_t n = strlen(buf);
  snprintf(buf + n, cap - n, "%s%s%u", (n > 0u) ? "," : "", (level & 1u) ? "~" : "", level / 2u + 1u);
}

// Replay a stream; the number of models that differ from Vampire's.
static int replay(const char *text, const char *label, int *models) {
  Vsat *s = vsat_new();
  u32 cap = 1u << 16;
  u8 *used = (u8 *)calloc(cap, 1), *sel = (u8 *)calloc(cap, 1);
  i32 lits[256];
  char want[4096], got[4096], gone[4096];
  u32 nvars = 0u;
  int bad = 0, line = 0;
  *models = 0;
  for (const char *p = text; *p != '\0';) {
    const char *end = p;
    while (*end != '\0' && *end != ';' && *end != '\n') {
      end++;
    }
    line++;
    char row[8192];
    size_t n = (size_t)(end - p) < sizeof row - 1u ? (size_t)(end - p) : sizeof row - 1u;
    memcpy(row, p, n);
    row[n] = '\0';
    p = (*end != '\0') ? end + 1 : end;
    if (row[0] == 'n') {
      s->amm = 0u;
    } else if (row[0] == 'v') {
      nvars = (u32)atoi(row + 2);
      vsat_ensure_vars(s, nvars);
    } else if (row[0] == 'u') {
      used[level_of(atoi(row + 2))] = 1u;
    } else if (row[0] == 'p') {
      long lit = strtol(row + 2, NULL, 10);
      if (lit == 0 || lit < -(long)nvars || lit > (long)nvars) {
        bad++;
        break;
      }
      vsat_suggest(s, level_of((int)lit));
    } else if (row[0] == 'c') {
      u32 k = 0u;
      for (char *q = row + 1; *q != '\0' && k < 256u;) {
        char *e;
        long x = strtol(q, &e, 10);
        if (e == q) {
          break;
        }
        lits[k++] = (i32)x;
        q = e;
      }
      vsat_add_clause(s, lits, k);
    } else if (row[0] == 'm') {
      (*models)++;
      got[0] = gone[0] = '\0';
      if (vsat_solve(s) != 1) {
        snprintf(got, sizeof got, "(not satisfiable)");
      }
      for (u32 v = 1; v <= nvars; v++) {
        int a = vsat_value(s, v);
        u32 pos = 2u * (v - 1u), neg = pos + 1u;
        u8 want_pos = (a == 1 && used[pos]) ? 1u : 0u;
        u8 want_neg = (a == 0 && used[neg]) ? 1u : 0u;
        if (want_pos && !sel[pos]) {
          level_text(got, sizeof got, pos);
        }
        if (!want_pos && sel[pos]) {
          level_text(gone, sizeof gone, pos);
        }
        if (want_neg && !sel[neg]) {
          level_text(got, sizeof got, neg);
        }
        if (!want_neg && sel[neg]) {
          level_text(gone, sizeof gone, neg);
        }
        sel[pos] = want_pos;
        sel[neg] = want_neg;
      }
      size_t gl = strlen(got);
      snprintf(got + gl, sizeof got - gl, " | %s", gone);
      snprintf(want, sizeof want, "%s", row + 2);
      size_t wl = strlen(want);
      while (wl > 0u && want[wl - 1u] == ' ') {
        want[--wl] = '\0';
      }
      gl = strlen(got);
      while (gl > 0u && got[gl - 1u] == ' ') {
        got[--gl] = '\0';
      }
      if (strcmp(want, got) != 0) {
        if (bad == 0) {
          fprintf(stderr, "  %s: model %d (stream line %d): Vampire %s, vsat %s\n",
                  label, *models, line, want, got);
        }
        bad++;
      }
    }
  }
  free(used);
  free(sel);
  vsat_free(s);
  return bad;
}

// LAT030-1: the negated conjecture splits into six ground negative
// units, named last literal first; each refutation moves to the next.
static const char *k_lat030 =
  "v 1;u 1;u -1;v 2;u 2;u -2;v 3;u 3;u -3;v 4;u 4;u -4;v 5;u 5;u -5;v 6;u 6;"
  "u -6;c -1 -2 -3 -4 -5 -6;m ~1 | ;c 1;m 1,~2 | ~1;c 2;m 2,~3 | ~2;c 3;c 3;"
  "m 3,~4 | ~3;c 4;m 4,~5 | ~4;c 5;m 5,~6 | ~5;c 6;";

// SYO678-1 (aac=none): the first nine models, through refutations and
// re-derived split clauses.
static const char *k_syo678 =
  "v 1;u 1;v 2;u 2;v 3;u 3;v 4;u 4;c 1 2 3 4;m 2 | ;v 5;u 5;v 6;u 6;v 7;u 7;"
  "v 8;u 8;c 5 6 7 8;m 5 | ;v 9;u 9;c 9 6 7 8;m 6 | ;v 10;u 10;v 11;u 11;"
  "v 12;u 12;c 9 10 11 12;m 9 | ;v 13;u 13;c 13 10 11 12;m 10 | ;v 14;u 14;"
  "v 15;u 15;v 16;u 16;c 13 14 15 16;m 13 | ;v 17;u 17;c 17 14 15 16;"
  "m 14 | ;c -2 -6 -10 -14;m 3 | 2;c 17 2 7 4;c 17 2 11 4;c 17 2 7 8;"
  "c 17 2 11 8;c 17 2 15 4;v 18;u 18;c 18 2 11 4;c 17 2 15 8;c 17 2 11 12;"
  "c 18 2 15 4;c 18 2 11 8;v 19;u 19;u -2;c -6 19 -2;c 17 2 15 12;v 20;u 20;"
  "c 17 2 20 8;c 18 2 15 8;c 18 2 11 12;v 21;u 21;c 21 2 15 4;c 17 2 20 12;"
  "c 17 2 15 16;c 18 2 15 12;c 18 2 20 8;c 21 2 15 8;c 17 2 20 16;"
  "c 18 2 20 12;c 18 2 15 16;c 21 2 20 8;c 21 2 15 12;c 18 2 20 16;v 22;"
  "u 22;c 18 2 22 12;c 21 2 20 12;c 21 2 15 16;v 23;u 23;c 23 2 20 8;"
  "c 18 2 22 16;c 21 2 20 16;c 21 2 22 12;c 23 2 20 12;c 21 2 22 16;"
  "c 23 2 22 12;c 23 2 20 16;v 24;u 24;c 21 2 24 16;c 23 2 22 16;v 25;u 25;"
  "c 25 2 22 12;c 23 2 24 16;c 25 2 22 16;c 25 2 24 16;v 26;u 26;"
  "c 26 2 24 16;u -1;c -5 19 -1;v 27;u 27;c -6 -10 27 -2;c -14 -10 -6 -2;"
  "m ~1,2 | 6;";

static void test_replays(int argc, char **argv) {
  TEST_BEGIN("vsat/replay");
  int models;
  CHECK_EQ(replay(k_lat030, "LAT030-1", &models), 0);
  CHECK_EQ(models, 6);
  CHECK_EQ(replay(k_syo678, "SYO678-1", &models), 0);
  CHECK_EQ(models, 9);
  CHECK_EQ(replay("v 3;u 1;p 1;u -2;p -2;u 3;p 3;c 1 -2 3;m 1 |", "alpa=true", &models), 0);
  CHECK_EQ(models, 1);
  CHECK_EQ(replay("v 3;u -1;p 1;u -2;p 2;u -3;p 3;c -1 -2 -3;m ~2 |", "alpa=false", &models), 0);
  CHECK_EQ(models, 1);
  for (int i = 1; i < argc; i++) {
    FILE *f = fopen(argv[i], "rb");
    CHECK(f != NULL);
    if (f == NULL) {
      continue;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)n + 1u);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    int bad = replay(buf, argv[i], &models);
    printf("  %s: %d of %d models as Vampire's\n", argv[i], models - bad, models);
    CHECK_EQ(bad, 0);
    free(buf);
  }
}

// vsat_changes names every var whose value moved since it was last read,
// whatever the clause did: a flipped var, one the minimizer now keeps or
// drops, or one fixed at level 0; and without the minimizer.
static void test_changes(void) {
  TEST_BEGIN("vsat/changes");
  enum { NV = 90 };
  u32 seed = 7u, missed = 0u, moves = 0u, listed = 0u, solves = 0u;
  for (u32 round = 0u; round < 40u; round++) {
    Vsat *s = vsat_new();
    int   last[NV + 1];
    s->amm = round < 20u;
    for (u32 v = 0u; v <= NV; v++) {
      last[v] = 2;
    }
    for (u32 step = 0u; step < 200u; step++) {
      u32 nv = 40u + step * (NV - 40u) / 199u;
      vsat_ensure_vars(s, nv);
      i32 cl[4];
      u32 n = 1u + (step % 23u != 0u) * (1u + step % 3u);
      for (u32 k = 0u; k < n; k++) {
        seed  = seed * 1103515245u + 12345u;
        cl[k] = (i32)(1u + (seed >> 16) % nv) * (((seed >> 9) & 1u) ? 1 : -1);
      }
      vsat_add_clause(s, cl, n);
      if (vsat_solve(s) != 1) {
        break;
      }
      const u32 *vars;
      u32 n_vars = vsat_changes(s, &vars), at = 0u;
      solves++;
      listed += n_vars;
      for (u32 v = 1u; v <= nv; v++) {
        u8  named = at < n_vars && vars[at] == v;
        int now   = vsat_value(s, v);
        at     += named;
        moves  += now != last[v];
        missed += now != last[v] && !named;
        last[v] = now;
      }
      missed += at != n_vars;
    }
    vsat_free(s);
  }
  CHECK_EQ(missed, 0u);
  CHECK(solves > 1000u && moves > solves / 4u);
  CHECK(listed < solves * (NV / 4u));
}

int main(int argc, char **argv) {
  test_decision_order();
  test_negative_names();
  test_changes();
  test_replays(argc, argv);
  TEST_REPORT();
}
