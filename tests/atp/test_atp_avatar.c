// test_atp_avatar.c - AVATAR refutations under FindProof --proof, checked by
// CheckProof (tools/proof_check.c).
//
// Each problem of tests/atp/data/avatar/ is refuted by the superposition
// lane's sup-av attempt (AVATAR on, first-negative selection) only through
// the guard theory: the proof prints avatar_definition,
// avatar_component_clause, avatar_split_clause and avatar_contradiction_clause
// records and closes with avatar_sat_refutation over an unsatisfiable core
// of the split and refutation clauses.  CheckProof must verify every step:
// the SAT refutation propositionally (the CDCL solver), a split clause from
// its original and the definitions, and a definition whose body mentions a
// Skolem constant of the negated conjecture (skolem_split.p; CheckProof
// abstained on such definitions before).  many_components.p needs more
// than the 256 guards the bitset layer had; incremental.p a guard theory
// the old node-budgeted DPLL could not close.  The three run again under
// THVM_FOL_VAVATAR=1, Vampire's component names, SAT solver and model
// updates (src/vsat/), which must leave refutations CheckProof verifies;
// vampire_names.p checks the names and the first models themselves.
//
// Each run is a FindProof run in a forked child over the FindProof
// translation unit with its main renamed (FINDPROOF_LIB); the checker runs
// on the printed proof the same way.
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

static char g_out[1 << 20];
static int  g_keep_stderr = 0;

// Read fd to EOF into g_out.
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

// FindProof ARGV... in a forked child (argv[0] included), stdout into g_out.
static void run_findproof(int argc, char **argv) {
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
    if (g_keep_stderr) {
      dup2(fd[1], 2);
    } else {
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, 2);
      }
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
  snprintf(path, cap, "%.*s/data/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void test_problem(const char *file, const char *want) {
  char path[1024];
  data_path(file, path, sizeof path);
  // The sup lane's flags (tools/atp_cli/main.c SCHEDULE[]) in this
  // process: --lane would re-exec argv[0].
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--proof",
                (char *)"--wall=20", (char *)"--fof-sup=1",
                (char *)"--fof-sup-only=sup-av", path};
  run_findproof(7, fp);
  char what[512];
  char status[64];
  snprintf(status, sizeof status, "SZS status %s", want);
  snprintf(what, sizeof what, "want %s with a proof, got:\n%.300s", want, g_out);
  check(strstr(g_out, status) != NULL && strstr(g_out, "SZS output end Proof") != NULL,
        file, what);
  check(strstr(g_out, "avatar_sat_refutation") != NULL &&
            strstr(g_out, "avatar_split_clause") != NULL &&
            strstr(g_out, "avatar_component_clause") != NULL,
        file, "the proof is not an AVATAR refutation");
  const char *a = strstr(g_out, "% SZS output start");
  const char *b = strstr(g_out, "% SZS output end");
  if (a == NULL || b == NULL) {
    return;
  }
  b = strchr(b, '\n');
  char tmp[] = "/tmp/test_atp_avatar_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, file, "mkstemp failed");
    return;
  }
  size_t len = (b != NULL) ? (size_t)(b + 1 - a) : strlen(a);
  check(write(fd, a, len) == (ssize_t)len, file, "short write");
  close(fd);
  // Named CheckProof: the strict ProoVer profile, which verifies the
  // leaves against the problem file.
  char *cp[] = {(char *)"CheckProof", (char *)"--szs", tmp};
  run_findproof(3, cp);
  unlink(tmp);
  snprintf(what, sizeof what, "want VerifiedGood from CheckProof, got:\n%.300s", g_out);
  check(strstr(g_out, "SZS status VerifiedGood") != NULL, file, what);
}

// Vampire's names: the negated conjecture's three ground negative
// components are named last literal first (~1 for ~r(c)), the first model
// selects ~1 alone, and each branch refutation moves to the next literal,
// with the refuted literal's complement (aac=ground) selected.
static void test_vampire_names(void) {
  char path[1024];
  data_path("avatar/vampire_names.p", path, sizeof path);
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--wall=20",
                (char *)"--fof-sup=1", (char *)"--fof-sup-only=sup-av", path};
  setenv("THVM_FOL_TRACE_GIVEN", "1", 1);
  g_keep_stderr = 1;
  run_findproof(6, fp);
  g_keep_stderr = 0;
  unsetenv("THVM_FOL_TRACE_GIVEN");
  char what[512];
  snprintf(what, sizeof what, "want Unsatisfiable, got:\n%.300s", g_out);
  check(strstr(g_out, "SZS status Unsatisfiable") != NULL, "vampire_names.p", what);
  const char *split = strstr(g_out, "[TG] split: ");
  const char *first = strstr(g_out, "[TG] recomputeModel: +:");
  check(split != NULL && strncmp(split, "[TG] split: ~3 ~2 ~1\n", 21) == 0,
        "vampire_names.p", "the split clause is not ~1 | ~2 | ~3 named last literal first");
  check(first != NULL && strncmp(first, "[TG] recomputeModel: +: ~1\n", 27) == 0,
        "vampire_names.p", "the first model does not select ~1 alone");
  check(strstr(g_out, "[TG] proved: ~1\n[TG] recomputeModel: +: 1 ~2\n[TG] recomputeModel: -: ~1\n") != NULL,
        "vampire_names.p", "refuting ~1 does not move the model to 1, ~2");
  check(strstr(g_out, "[TG] proved: ~2\n[TG] recomputeModel: +: 2 ~3\n[TG] recomputeModel: -: ~2\n") != NULL,
        "vampire_names.p", "refuting ~2 does not move the model to 2, ~3");
}

int main(void) {
  test_problem("avatar/many_components.p", "Unsatisfiable");
  test_problem("avatar/incremental.p", "Unsatisfiable");
  test_problem("avatar/skolem_split.p", "Theorem");
  setenv("THVM_FOL_VAVATAR", "1", 1);
  test_problem("avatar/many_components.p", "Unsatisfiable");
  test_problem("avatar/incremental.p", "Unsatisfiable");
  test_problem("avatar/skolem_split.p", "Theorem");
  test_vampire_names();
  unsetenv("THVM_FOL_VAVATAR");
  printf("test_atp_avatar: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
