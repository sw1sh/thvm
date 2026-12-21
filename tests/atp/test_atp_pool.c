// Exercise worker handoff and cleanup independently of any proof search.
#define FINDPROOF_LIB 1
#include "../../tools/thvm_atp_cli.c"

enum { LARGE_ANSWER = 256 * 1024 };
typedef enum { DIRECT, MANY, STALL, EARLY_EXIT } PoolMode;

typedef struct {
  PoolMode mode;
  int      attempts;
} PoolCase;

static char *pool_answer(const char *text, size_t *len) {
  *len = strlen(text);
  return tptp_sys_strdup(text);
}

static char *pool_attempt(PoolCase *test, const char *name, double seconds, size_t *len) {
  if (test->mode == STALL) {
    pause();
    _exit(33);
  }
  if (test->mode == EARLY_EXIT && g_lemma_producer == 1u) {
    _exit(17);
  }
  if (!strcmp(name, "skip") || seconds <= 0.0 || g_lemma_producer == 0u) {
    return pool_answer("Theorem\ninvalid slice\n", len);
  }
  // With two workers only one champion is kept. Each lap doubles
  // the limit for the other slice, even in a reused process.
  u32 ticket = g_lemma_producer - 1u;
  if ((ticket % 2u == 0u) != !strcmp(name, "champion") ||
      (ticket % 2u == 1u && ticket < 12u && fabs(seconds - ldexp(0.01, ticket / 2u)) > 1e-8)) {
    return pool_answer("Theorem\nincorrect budget\n", len);
  }
  test->attempts++;
  if (test->attempts == 1) {
    return pool_answer("Unsatisfiable", len);
  }
  if (test->attempts < 4) {
    return pool_answer("Timeout\n", len);
  }
  g_tptp_load.model_attempted = 1u;
  char *out = malloc(LARGE_ANSWER + 1u);
  if (out == NULL) {
    _exit(19);
  }
  memcpy(out, "Unsatisfiable\n", 14u);
  memset(out + 14u, 'a' + (int)(ticket % 26u), LARGE_ANSWER - 14u);
  out[LARGE_ANSWER] = '\0';
  *len = LARGE_ANSWER;
  return out;
}

static char *pool_fixture(void *arg, double seconds, size_t *len) {
  PoolCase *test = arg;
  if (test->mode == DIRECT || g_tptp_slices == NULL || seconds <= 0.0) {
    return pool_answer("Satisfiable\n", len);
  }
  tptp_slice_add("champion", 0.0, &TPTP_UEQ_CHAMPIONS[0], NULL);
  tptp_slice_add("skip", 0.0, NULL, NULL);
  tptp_slice_add("unit", 0.01, NULL, &TPTP_UEQ_ENCOMPASS);
  if (g_tptp_dispatch.start(g_tptp_dispatch.arg) <= 0) {
    return pool_answer("Slices\n", len);
  }
  double limit;
  const TptpSlice *sl;
  while ((sl = g_tptp_dispatch.take(g_tptp_dispatch.arg, &limit)) != NULL) {
    u32 ticket = g_lemma_producer - 1u;
    if (sl->shuffle != (ticket < 2u ? 0u : (ticket + 1u) * 0x9e3779b9u) ||
        (sl->cfg ? sl->cfg->shuffle : sl->lane->shuffle) != 0u) {
      return pool_answer("Theorem\nincorrect retry order\n", len);
    }
    char *result = pool_attempt(test, sl->name, limit, len);
    if (tptp_pool_decided(result, *len)) {
      return result;
    }
    free(result);
  }
  return pool_answer("Timeout\n", len);
}

static int pool_case(PoolMode mode, int cores, int share) {
  PoolCase test = {mode, 0};
  size_t len = 0u;
  volatile sig_atomic_t pids[2] = {-1, -1};
  g_tptp_load.model_attempted = 0u;
  char *out = tptp_pool(pool_fixture, &test, mode == STALL ? 0.08 : 4.0,
                        cores, share, pids, &len);
  int ok = out != NULL && len == strlen(out) && pids[0] == -1 && pids[1] == -1 &&
           g_tptp_slices == NULL && g_tptp_dispatch.start == NULL &&
           g_tptp_ueq_lane == NULL && g_lemma_log == NULL &&
           test.attempts == 0;
  if (cores == 1 || mode == DIRECT) {
    ok = ok && !strcmp(out, "Satisfiable\n");
  } else if (mode == STALL) {
    ok = ok && !strcmp(out, "Timeout\n");
  } else {
    ok = ok && len == LARGE_ANSWER && !memcmp(out, "Unsatisfiable\n", 14u) &&
         g_tptp_load.model_attempted && (!strcmp(g_tptp_winner, "champion") ||
                                         !strcmp(g_tptp_winner, "unit"));
    for (size_t i = 15u; ok && i < len; i++) {
      ok = out[i] == out[14];
    }
  }
  free(out);
  if (!ok) {
    fprintf(stderr, "worker pool case %d cores %d share %d length %zu\n", mode, cores, share, len);
  }
  return ok;
}

static int pool_orders(void) {
  u32 a[PR_MAX_EQNS], b[PR_MAX_EQNS];
  u8 seen[PR_MAX_EQNS] = {0};
  tptp_ueq_order(a, PR_MAX_EQNS, 0u);
  for (u32 i = 0; i < PR_MAX_EQNS; i++) {
    if (a[i] != i) {
      return 0;
    }
  }
  tptp_ueq_order(a, PR_MAX_EQNS, 0x9e3779b9u);
  tptp_ueq_order(b, PR_MAX_EQNS, 0x9e3779b9u);
  u32 changed = 0u;
  for (u32 i = 0; i < PR_MAX_EQNS; i++) {
    if (a[i] >= PR_MAX_EQNS || a[i] != b[i] || seen[a[i]]++) {
      return 0;
    }
    changed += a[i] != i;
  }
  tptp_ueq_order(b, PR_MAX_EQNS, 2u * 0x9e3779b9u);
  return changed && memcmp(a, b, sizeof a) != 0;
}

int main(void) {
  pid_t unrelated = fork();
  if (unrelated == 0) {
    _exit(37);
  }
  if (unrelated < 0) {
    return 1;
  }
  int ok = pool_orders() && pool_case(DIRECT, 2, 0) && pool_case(MANY, 1, 0) &&
           pool_case(MANY, 2, 1) && pool_case(STALL, 2, 0) &&
           pool_case(EARLY_EXIT, 2, 0) && pool_case(MANY, 2, 0);
  int st = 0;
  if (waitpid(unrelated, &st, 0) != unrelated || !WIFEXITED(st) || WEXITSTATUS(st) != 37) {
    return 1;
  }
  if (!ok || waitpid(-1, &st, WNOHANG) != -1 || errno != ECHILD) {
    return 1;
  }
  puts("worker pool handoff, retry, deadline and reaping passed");
  return 0;
}
