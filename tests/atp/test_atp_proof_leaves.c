// FindProof --proof (tools/atp_cli/fof_split.c, szs.c): every leaf of an
// untyped first-order proof that the front end derived cites its
// derivation, and only the problem's own formulas cite file().  The search
// prints a leaf with its variables as X0, X1, ...; a unit the Horn release
// derived carries V0, V1, ..., and without the canonical presentation
// (--canon-input=0, the twee-raw lanes) nothing renames them, so the leaf
// must be matched to its unit up to variable names.  Before that a derived
// unit was printed as an axiom of the problem file, and a proof checker
// rejected it (a Skolem constant of the conjecture in an axiom).  Each run
// is a direct FindProof run in a forked child, on tests/atp/data/fof/.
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

// FindProof --szs --proof --wall=WALL [FLAG...] PATH in a forked child;
// its stdout lands in g_out.
static void run_proof(const char *path, int wall, const char *const *flags, int n_flags) {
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
    char wallarg[32];
    snprintf(wallarg, sizeof wallarg, "--wall=%d", wall);
    char *argv[16] = {(char *)"FindProof", (char *)"--szs", (char *)"--proof", wallarg};
    int argc = 4;
    for (int i = 0; i < n_flags && argc < 14; i++) {
      argv[argc++] = (char *)flags[i];
    }
    argv[argc++] = (char *)path;
    int rc = findproof_main(argc, argv);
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
}

// The first cnf record of the proof that cites file(), or NULL.  The
// problem's formulas are fof records; a cnf leaf on file() is a unit the
// front end made and printed as if the problem stated it.
static const char *cnf_file_leaf(const char *out) {
  for (const char *p = out; p != NULL && *p != '\0'; ) {
    const char *eol = strchr(p, '\n');
    size_t len = (eol != NULL) ? (size_t)(eol - p) : strlen(p);
    if (strncmp(p, "cnf(", 4) == 0) {
      for (size_t i = 0; i + 6 <= len; i++) {
        if (strncmp(p + i, " file(", 6) == 0) {
          return p;
        }
      }
    }
    p = (eol != NULL) ? eol + 1 : NULL;
  }
  return NULL;
}

// Some record r(<variable>,a) = true cites a hyper-resolution step.
static int r_cites_hyper(const char *out) {
  static const char tail[] = ",a) = true, inference(hyper_resolution";
  for (const char *p = strstr(out, "r(X"); p != NULL; p = strstr(p + 1, "r(X")) {
    const char *q = p + 3;
    while (*q >= '0' && *q <= '9') {
      q++;
    }
    if (q > p + 3 && strncmp(q, tail, sizeof tail - 1) == 0) {
      return 1;
    }
  }
  return 0;
}

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void test_horn_release_leaf(void) {
  char path[1024];
  data_path("fof/horn_release_vars.p", path, sizeof path);
  static const char *const canon_on[]  = {"--fof-sat=0"};
  static const char *const canon_off[] = {"--fof-sat=0", "--canon-input=0"};
  struct { const char *name; const char *const *flags; int n; } runs[] = {
    {"horn_release_vars.p", canon_on, 1},
    {"horn_release_vars.p --canon-input=0", canon_off, 2},
  };
  for (int i = 0; i < 2; i++) {
    run_proof(path, 20, runs[i].flags, runs[i].n);
    char what[66000];
    snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
    check(strstr(g_out, "SZS status Theorem") != NULL &&
              strstr(g_out, "SZS output end Proof") != NULL,
          runs[i].name, what);
    const char *bad = cnf_file_leaf(g_out);
    snprintf(what, sizeof what, "a derived unit cites the problem file:\n%.*s", 300,
             (bad != NULL) ? bad : "");
    check(bad == NULL, runs[i].name, what);
    snprintf(what, sizeof what, "r(X,a) does not cite its hyper-resolution chain:\n%s", g_out);
    check(r_cites_hyper(g_out), runs[i].name, what);
  }
}

int main(void) {
  test_horn_release_leaf();
  printf("test_atp_proof_leaves: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
