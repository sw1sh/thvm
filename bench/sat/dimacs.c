// dimacs: the satisfiability solver of src/cdcl/ on one file in DIMACS
// form, printing as the SAT competition's solvers do, so that a script can
// run it beside CaDiCaL and Kissat (bench/sat/README.md).
//
//   dimacs [--plain] [--time=SECONDS] FILE
//
// Exit status 10 satisfiable, 20 unsatisfiable, 0 unknown. A model is
// checked against the clauses read before it is claimed.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
#define fn static inline

#include "../../src/cdcl/_.c"
#include "../../src/cdcl/solve.c"
#include "../../src/cdcl/core.c"
#include "../../src/cdcl/simp.c"

static double g_deadline;

static double seconds(void) {
  return (double)clock() / CLOCKS_PER_SEC;
}

static int late(void *arg) {
  (void)arg;
  return g_deadline > 0.0 && seconds() > g_deadline;
}

static void die(const char *what) {
  fprintf(stderr, "dimacs: %s\n", what);
  exit(1);
}

// The next integer of the file; 0 at its end with *end set.
static int next_int(FILE *f, int *end) {
  int c = getc(f);
  while (c != EOF && c != '-' && (c < '0' || c > '9')) {
    if (c == 'c' || c == 'p') {
      while (c != EOF && c != '\n') {
        c = getc(f);
      }
    }
    c = (c == EOF) ? EOF : getc(f);
  }
  if (c == EOF) {
    *end = 1;
    return 0;
  }
  int neg = c == '-';
  long x = neg ? 0 : c - '0';
  for (c = getc(f); c >= '0' && c <= '9'; c = getc(f)) {
    x = 10 * x + (c - '0');
    if (x > 0x3FFFFFFF) {
      die("variable too large");
    }
  }
  return neg ? -(int)x : (int)x;
}

static int satisfied(const Cdcl *s, const CdclVec *all) {
  int held = 0;
  for (u32 i = 0; i < all->n; i++) {
    u32 l = all->d[i];
    if (l == CDCL_NONE) {
      if (!held) {
        return 0;
      }
      held = 0;
    } else {
      held |= s->model[cdcl_var(l)] == (signed char)((l & 1u) ^ 1u);
    }
  }
  return 1;
}

int main(int argc, char **argv) {
  const char *file = NULL;
  int plain = 0;
  double limit = 0.0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--plain") == 0) {
      plain = 1;
    } else if (strncmp(argv[i], "--time=", 7) == 0) {
      limit = atof(argv[i] + 7);
    } else {
      file = argv[i];
    }
  }
  FILE *f = (file != NULL) ? fopen(file, "r") : NULL;
  Cdcl *s = cdcl_new();
  if (f == NULL || s == NULL) {
    die("usage: dimacs [--plain] [--time=SECONDS] FILE");
  }
  CdclVec all = { NULL, 0u, 0u };
  u32 first = 0u;
  for (int end = 0;;) {
    int x = next_int(f, &end);
    if (end) {
      break;
    }
    u32 v = (u32)(x < 0 ? -x : x);
    while (v > s->nvars) {
      if (cdcl_new_var(s) == CDCL_NONE) {
        die("out of memory");
      }
    }
    if (!cdcl_push_scratch(&all.d, &all.n, &all.cap, x == 0 ? CDCL_NONE : cdcl_lit(v - 1u, x < 0))) {
      die("out of memory");
    }
    if (x == 0) {
      cdcl_add_clause(s, all.d + first, all.n - 1u - first);
      first = all.n;
    }
  }
  fclose(f);
  double start = seconds();
  g_deadline = (limit > 0.0) ? start + limit : 0.0;
  s->poll = late;
  int r = plain ? cdcl_solve(s, NULL, 0u, 0u) : cdcl_solve_simp(s, NULL, 0u, 0u);
  double took = seconds() - start;
  if (r == 1 && !satisfied(s, &all)) {
    die("WRONG MODEL");
  }
  printf("c solve %.3f s conflicts %llu propagations %llu restarts %llu cleanups %llu tiers %u %u vivified %llu of %llu walks %llu of %llu shrunk %llu subsumed %llu decisions %llu merged %llu factored %llu\n", took,
         (unsigned long long)s->conflicts, (unsigned long long)s->propagations, (unsigned long long)s->restarts,
         (unsigned long long)s->reductions, s->tier1, s->tier2, (unsigned long long)s->vivified, (unsigned long long)s->vivify_tried,
         (unsigned long long)s->walked, (unsigned long long)s->walks, (unsigned long long)s->shrunk,
         (unsigned long long)s->subsumed, (unsigned long long)s->decisions, (unsigned long long)s->merged,
         (unsigned long long)s->factored);
  printf("s %s\n", r == 1 ? "SATISFIABLE" : r == 0 ? "UNSATISFIABLE" : "UNKNOWN");
  cdcl_free(s);
  free(all.d);
  return r == 1 ? 10 : r == 0 ? 20 : 0;
}
