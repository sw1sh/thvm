// FindProof --proof (tools/atp_cli/fof_split.c, szs.c): every leaf of an
// untyped first-order proof that the front end derived cites its
// derivation, and only the problem's own formulas cite file().  The search
// prints a leaf with its variables as X0, X1, ...; a unit the Horn release
// derived carries V0, V1, ..., and without the canonical presentation
// (--canon-input=0, the twee-raw lanes) nothing renames them, so the leaf
// must be matched to its unit up to variable names.  Before that a derived
// unit was printed as an axiom of the problem file, and a proof checker
// rejected it (a Skolem constant of the conjecture in an axiom).  And a
// one-core schedule slot whose front end decided prints the proof whatever
// its own limit left.  And a completion proof under encompassment
// demodulation is emitted and checks.  And the clausal lanes read an
// input clause's $false literal as false, with a proof CheckProof
// verifies, and the front end counts a large problem's symbols past a
// quantifier's variable list, and a problem past the label range proves
// from the records the text-level SInE selects.  And a definition of a
// predicate nothing else uses goes when the rest is unit equations (the
// proof cites only the equations), and stays when the goal uses it.  And
// SInE over included formulas only keeps a no-include problem whole.  And
// an input clause X != c | p(X) enters as p(c).  And SInE goal guessing
// seeds a formula with a symbol no other formula uses.  And the equality
// proxy proves with a checked proof and claims no model.  And a saturation
// after the pure predicate cascade claims a model.  And nested equivalences
// are named with checked definitions.  Each run is a FindProof
// run in a forked child, on tests/atp/data/fof/ and tests/atp/data/ueq/.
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

// FindProof --szs --proof --wall=WALL [FLAG...] PATH in a forked child,
// when SLICE is not NULL as that schedule slice, a one-core slot with the
// schedule's wall at WALL; its stdout lands in g_out.
// run_proof also reads the child's stderr (the give-up reasons) when set.
static int g_run_stderr = 0;

static void run_proof(const char *path, int wall, const char *const *flags, int n_flags,
                      const char *slice) {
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
    int dn = g_run_stderr ? fd[1] : open("/dev/null", O_WRONLY);
    if (dn >= 0) {
      dup2(dn, 2);
    }
    char wallarg[32];
    snprintf(wallarg, sizeof wallarg, "--wall=%d", wall);
    if (slice != NULL) {
      setenv("FINDPROOF_SLICE", slice, 1);
      setenv("FINDPROOF_EMIT_WALL", wallarg + strlen("--wall="), 1);
    } else {
      unsetenv("FINDPROOF_SLICE");
      unsetenv("FINDPROOF_EMIT_WALL");
    }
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
    run_proof(path, 20, runs[i].flags, runs[i].n, NULL);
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

// A one-core schedule slot whose front end decided the problem rebuilds its
// proof on the schedule's wall even when its own limit is spent: the
// one-core schedule gives a lane as little as 1 s, and a Horn release that
// used it printed Theorem with no proof (LCL786_5 and SCT241_5 of TPTP).
// The later --wall, the slot's limit, wins.
static void test_slice_rebuild(void) {
  char path[1024];
  data_path("fof/horn_release_vars.p", path, sizeof path);
  static const char *const flags[] = {"--fof-sat=0", "--wall=0.3"};
  run_proof(path, 20, flags, 2, "wm");
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "SZS output end Proof") != NULL,
        "horn_release_vars.p as a slice at --wall=0.3", what);
}

// The front end sizes its label range from fof_symbol_bound's count of
// the distinct symbols in the text.  The count read the comma of a
// quantifier's variable list, ![X,Y], as the end of the formula field
// and skipped the rest of the formula, so the parser of a large problem
// whose symbols follow such lists (HWV094+1, HWV123+1, BIO004+1 of TPTP)
// ran out of labels and gave up: "problem exceeds symbol bound".
static void test_symbol_bound_brackets(void) {
  const u32 n = 70000u;
  size_t cap = (size_t)n * 48u + 64u;
  char *text = (char *)malloc(cap);
  if (text == NULL) {
    check(0, "symbol bound", "malloc failed");
    return;
  }
  size_t len = 0;
  for (u32 i = 0; i < n; i++) {
    len += (size_t)snprintf(text + len, cap - len, "fof(a%u, axiom, ! [X,Y] : p(X,Y,c%u)).\n", i, i);
  }
  int bound = fof_symbol_bound(text);
  free(text);
  char what[128];
  snprintf(what, sizeof what, "want at least %u symbols counted, got %d", n + 1u, bound);
  check(bound >= (int)n + 1, "symbol bound", what);
}

// tp_sine_text: a text past the label range is cut down to what SInE
// selects from its conjecture, before a formula is parsed.  The chain
// p(a) -> q -> r from the conjecture's symbols stays, the unrelated units
// go, and the selection marks the solve pruned.  A deferred include body
// (the chunk tp_preprocess never copied) lands at its include's offset,
// as an include range of the new text.
static void test_sine_text_select(void) {
  const char *name = "text SInE";
  const u32 n = 2000u;
  size_t cap = (size_t)n * 40u + 4096u;
  char *body = (char *)malloc(cap);
  if (body == NULL) {
    check(0, name, "malloc failed");
    return;
  }
  size_t len = 0;
  for (u32 i = 0; i < n; i++) {
    len += (size_t)snprintf(body + len, cap - len, "fof(u%u, axiom, junk(c%u)).\n", i, i);
  }
  len += (size_t)snprintf(body + len, cap - len,
                          "fof(r1, axiom, ![X]: (p(X) => q(X))).\n"
                          "fof(r2, axiom, ![X]: (q(X) => r(X))).\n");
  const char *main_text = "fof(f1, axiom, p(a)).\nfof(goal, conjecture, r(a)).\n";
  TsChunk chunks[2] = {{main_text, SIZE_MAX}, {body, 0}};
  char *out = NULL;
  TsRange *rng = NULL;
  u32 nrng = 0;
  g_tp_text_pruned = 0;
  int rc = tp_sine_text(chunks, 2u, NULL, 0u, 100u, 100u, &out, &rng, &nrng);
  check(rc == 1, name, "want a selection");
  if (rc == 1) {
    char what[512];
    snprintf(what, sizeof what, "want r1, r2, f1 and the goal, no junk, got:\n%.400s", out);
    check(strstr(out, "fof(r1,") != NULL && strstr(out, "fof(r2,") != NULL &&
              strstr(out, "fof(f1,") != NULL && strstr(out, "fof(goal,") != NULL &&
              strstr(out, "junk(") == NULL,
          name, what);
    check(g_tp_text_pruned, name, "want the solve marked pruned");
    const char *r1 = strstr(out, "fof(r1,");
    check(nrng == 1u && r1 != NULL && rng[0].lo == 0u && (size_t)(r1 - out) < rng[0].hi &&
              strstr(out, "fof(f1,") >= out + rng[0].hi,
          name, "want the include's records first, as one include range");
    free(out);
    free(rng);
  }
  g_tp_text_pruned = 0;
  rc = tp_sine_text(chunks, 1u, NULL, 0u, 100u, 100u, &out, &rng, &nrng);
  check(rc == 0 && !g_tp_text_pruned, name, "want a text within the symbol range left as it is");
  // A record the text ends inside (an open quote) is the parser's to report,
  // not a failed selection, which the caller reads as out of memory; with a
  // deferred include body the selection reports it itself.
  memcpy(body + len - 6, "('x).\n", 6);
  TsChunk bad[2] = {{body, SIZE_MAX}, {main_text, 0}};
  rc = tp_sine_text(bad, 1u, NULL, 0u, 100u, 100u, &out, &rng, &nrng);
  check(rc == 0, name, "want malformed problem text left to the parser");
  rc = tp_sine_text(chunks, 2u, NULL, 0u, 100u, 100u, &out, &rng, &nrng);
  check(rc == -3, name, "want a malformed deferred include body reported as such");
  free(body);
}

// A problem past the label range proves from the records SInE selects
// (before the selection: "problem exceeds symbol bound"), and a saturated
// selection claims no CounterSatisfiable.
static void test_sine_text_problem(void) {
  const u32 n = 160000u;
  static const char *const goals[2] = {"r(a)", "r(b)"};
  for (int k = 0; k < 2; k++) {
    char tmp[] = "/tmp/test_atp_sine_text_XXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) {
      check(0, "text SInE problem", "mkstemp failed");
      return;
    }
    FILE *f = fdopen(fd, "w");
    for (u32 i = 0; i < n; i++) {
      fprintf(f, "fof(u%u, axiom, junk(c%u)).\n", i, i);
    }
    fprintf(f, "fof(r1, axiom, ![X]: (p(X) => q(X))).\n"
               "fof(r2, axiom, ![X]: (q(X) => r(X))).\n"
               "fof(f1, axiom, p(a)).\n"
               "fof(goal, conjecture, %s).\n", goals[k]);
    fclose(f);
    run_proof(tmp, 10, NULL, 0, NULL);
    unlink(tmp);
    char what[66000];
    if (k == 0) {
      snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
      check(strstr(g_out, "SZS status Theorem") != NULL &&
                strstr(g_out, "SZS output end Proof") != NULL,
            "text SInE problem r(a)", what);
    } else {
      snprintf(what, sizeof what, "want no CounterSatisfiable claim:\n%s", g_out);
      check(strstr(g_out, "SZS status CounterSatisfiable") == NULL &&
                strstr(g_out, "SZS status") != NULL,
            "text SInE problem r(b)", what);
    }
  }
}

// A text past the bound without a record to select from goes on whole:
// tp_splice_huge puts each deferred include body back at its include, as
// an include range, and shifts the later ranges; then the clausifier, not
// the selection, gives up on a signature past the label range.
static void test_sine_text_no_seed(void) {
  const char *name = "text SInE without a seed";
  static const char body1[] = "% a comment\nfof(h1,axiom,r).\n";
  static const char body2[] = "fof(h2,axiom,s).\n";
  TpBuf out = {0};
  tp_buf_put(&out, "fof(a,axiom,p).\nfof(b,axiom,q).\n", 32);
  size_t *lo = (size_t *)malloc(sizeof(size_t));
  size_t *hi = (size_t *)malloc(sizeof(size_t));
  if (lo == NULL || hi == NULL) {
    check(0, name, "malloc failed");
    return;
  }
  lo[0] = 0u;
  hi[0] = 16u;
  u32 nr = 1u, cap = 1u;
  TsChunk huge[2] = {{body1, 16u}, {body2, 32u}};
  tp_splice_huge(&out, huge, 2u, &lo, &hi, &nr, &cap);
  char what[512];
  snprintf(what, sizeof what, "want both bodies in place without the comment, got:\n%s",
           out.s);
  check(strcmp(out.s, "fof(a,axiom,p).\nfof(h1,axiom,r).\nfof(b,axiom,q).\n"
                      "fof(h2,axiom,s).\n") == 0,
        name, what);
  check(nr == 3u && lo[0] == 0u && hi[0] == 16u && lo[1] == 16u && hi[1] == 33u &&
            lo[2] == 49u && hi[2] == 66u,
        name, "want the old range and one range per body");
  free(out.s);
  free(lo);
  free(hi);

  char tmp[] = "/tmp/test_atp_sine_noseed_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, name, "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  fprintf(f, "fof(rule, axiom, ![X,Y]: (r(X,Y) => s(X))).\n");
  for (u32 i = 0; i < 100000u; i++) {
    fprintf(f, "fof(f%u, axiom, r(c%u, 'd %u')).\n", i, i, i);
  }
  fclose(f);
  g_run_stderr = 1;
  run_proof(tmp, 10, NULL, 0, NULL);
  g_run_stderr = 0;
  unlink(tmp);
  char why[66000];
  snprintf(why, sizeof why, "want the clausifier's give-up, not the selection's:\n%.2000s", g_out);
  check(strstr(g_out, "problem exceeds symbol bound") != NULL &&
            strstr(g_out, "no conjecture selects") == NULL,
        name, why);
}

// Vampire's unused predicate definition removal (fof_drop_unused_defs_ueq):
// leq's definition goes when nothing else uses leq and the rest is unit
// equations, so no proof cites it; with leq in the goal it stays.  The
// polarity pass (fof_pd_records) reads the same definition first, and the
// head-argument stamps it leaves must not hide the definition here.
static void test_unused_definition(void) {
  static const char *const goals[2] = {"![X]: addition(zero,X) = X", "![X]: leq(zero,X)"};
  for (int k = 0; k < 2; k++) {
    char tmp[] = "/tmp/test_atp_unused_def_XXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) {
      check(0, "unused definition", "mkstemp failed");
      return;
    }
    FILE *f = fdopen(fd, "w");
    fprintf(f, "fof(comm, axiom, ![X,Y]: addition(X,Y) = addition(Y,X)).\n"
               "fof(unit, axiom, ![X]: addition(X,zero) = X).\n"
               "fof(order, axiom, ![X,Y]: (leq(X,Y) <=> addition(X,Y) = Y)).\n"
               "fof(goal, conjecture, %s).\n", goals[k]);
    fclose(f);
    setenv("THVM_TPTP_TRACE", "1", 1);
    g_run_stderr = 1;
    run_proof(tmp, 10, NULL, 0, NULL);
    g_run_stderr = 0;
    unsetenv("THVM_TPTP_TRACE");
    unlink(tmp);
    char what[66000];
    snprintf(what, sizeof what, "want a Theorem with a proof%s:\n%s",
             k == 0 ? " that does not cite order, the rest unit equations"
                    : " that cites order", g_out);
    int cites = strstr(g_out, ", order)") != NULL;
    int ueq = strstr(g_out, "unused predicate definition(s) removed: unit equalities left") != NULL;
    check(strstr(g_out, "SZS status Theorem") != NULL &&
              strstr(g_out, "SZS output end Proof") != NULL && cites == (k == 1) &&
              ueq == (k == 0),
          k == 0 ? "unused definition removed" : "used definition kept", what);
  }
}

// SInE over the included formulas only (--formula-sine-included, Vampire's
// ss=included) keeps every formula of a problem that includes nothing.
// Before, no record counted as the problem's own and the selection ran
// from the conjecture alone, losing p(X) | t and ~t, which no trigger
// reaches.
static void test_sine_included_no_include(void) {
  char tmp[] = "/tmp/test_atp_sine_inc_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, "SInE included, no include", "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  fprintf(f, "fof(a1, axiom, ![X]: (p(X) => q(X))).\n"
             "fof(a2, axiom, ![X]: (p(X) | t)).\n"
             "fof(a3, axiom, p(c1)).\n"
             "fof(a4, axiom, p(c2)).\n"
             "fof(a5, axiom, p(c3)).\n"
             "fof(a6, axiom, ~t).\n"
             "fof(goal, conjecture, q(a)).\n");
  fclose(f);
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=sup-sine",
                                      "--formula-sine-included=1", "--formula-sine-tolerance=1",
                                      "--formula-sine-depth=0", "--formula-sine-generality=0"};
  run_proof(tmp, 10, flags, 6, NULL);
  unlink(tmp);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "SZS output end Proof") != NULL,
        "SInE included, no include", what);
}

// CheckProof on the proof in g_out says VerifiedGood.
static void check_proof_verified(const char *name) {
  char what[66000];
  const char *a = strstr(g_out, "% SZS output start");
  const char *b = strstr(g_out, "% SZS output end");
  if (a == NULL || b == NULL) {
    return;
  }
  b = strchr(b, '\n');
  char tmp[] = "/tmp/test_atp_proof_leaves_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, name, "mkstemp failed");
    return;
  }
  size_t len = (b != NULL) ? (size_t)(b + 1 - a) : strlen(a);
  check(write(fd, a, len) == (ssize_t)len, name, "short write");
  close(fd);
  g_out[0] = '\0';
  int pfd[2];
  if (pipe(pfd) == 0) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
      close(pfd[0]);
      dup2(pfd[1], 1);
      char *argv[] = {(char *)"CheckProof", (char *)"--szs", tmp, NULL};
      int rc = findproof_main(3, argv);
      fflush(stdout);
      _exit(rc);
    }
    close(pfd[1]);
    size_t n = 0;
    ssize_t r;
    while ((r = read(pfd[0], g_out + n, sizeof g_out - 1 - n)) > 0) {
      n += (size_t)r;
    }
    g_out[n] = '\0';
    close(pfd[0]);
    if (pid > 0) {
      waitpid(pid, NULL, 0);
    }
  }
  unlink(tmp);
  snprintf(what, sizeof what, "want VerifiedGood from CheckProof, got:\n%.300s", g_out);
  check(strstr(g_out, "SZS status VerifiedGood") != NULL, name, what);
}

// Goal guessing for SInE (--formula-sine-gtg=4, Vampire's gtg=exists_sym):
// a3 holds k, a function symbol no other formula uses, so it is a seed, and
// the one wave of depth 1 reaches a2 from it.  Without goal guessing the
// goal reaches a1 alone, and the selection is no proof.
static void run_sine_gtg(const char *path, const char *gtg) {
  const char *flags[] = {"--fof-sup=1", "--fof-sup-only=sup-sine", "--formula-sine-tolerance=1",
                         "--formula-sine-depth=1", "--formula-sine-generality=0", gtg};
  run_proof(path, 10, flags, 6, NULL);
}

static void test_sine_goal_guessing(void) {
  char tmp[] = "/tmp/test_atp_sine_gtg_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, "SInE goal guessing", "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  fprintf(f, "fof(a1, axiom, ![X]: (p(X) => q(X))).\n"
             "fof(a2, axiom, ![X]: (r(X) => p(X))).\n"
             "fof(a3, axiom, r(a) & t(k)).\n"
             "fof(goal, conjecture, q(a)).\n");
  fclose(f);
  run_sine_gtg(tmp, "--formula-sine-gtg=0");
  char what[66000];
  snprintf(what, sizeof what, "want no verdict without goal guessing:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") == NULL &&
            strstr(g_out, "SZS status CounterSatisfiable") == NULL,
        "SInE without goal guessing", what);
  run_sine_gtg(tmp, "--formula-sine-gtg=4");
  snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "SZS output end Proof") != NULL,
        "SInE goal guessing exists_sym", what);
  check_proof_verified("SInE goal guessing exists_sym");
  setenv("THVM_FOL_VTGT", "2", 1);
  run_sine_gtg(tmp, "--formula-sine-gtg=0");
  unsetenv("THVM_FOL_VTGT");
  snprintf(what, sizeof what, "want no verdict from the SInE subset under tgt:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") == NULL &&
            strstr(g_out, "SZS status CounterSatisfiable") == NULL,
        "SInE subset under Vampire's preprocessing", what);
  unlink(tmp);
}

// Equality resolution with deletion on the input (fof_erd_inputs, Vampire's
// erd): ![X]: (X = c => p(X)) clausifies to X != c | p(X), which enters as
// p(c), also in a lane without destructive equality resolution of its own
// (vamp-lrg).  The proof derives p(c) from the cnf record in a step of its
// own, and CheckProof verifies it.
static void test_erd_input(void) {
  const char *name = "erd on input clauses";
  char tmp[] = "/tmp/test_atp_erd_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, name, "mkstemp failed");
    return;
  }
  FILE *f = fdopen(fd, "w");
  fprintf(f, "fof(ax, axiom, ![X]: (X = c => p(X))).\n"
             "fof(goal, conjecture, p(c)).\n");
  fclose(f);
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=vamp-lrg"};
  run_proof(tmp, 10, flags, 2, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem whose proof derives p(c) by erd:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, ", plain, X0 != c | p(X0), inference(cnf_transformation") != NULL &&
            strstr(g_out, ", plain, p(c), inference(equality_resolution_with_deletion") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// The equality proxy (--fol-ep, Vampire's ep): under RST the literals of
// ~p(X) | X = b, b = c and the goal's a != c become proxy literals, and
// with p(a) the transitivity axiom refutes them.  The proof prints the proxy's
// definition, a replacement step per input and the axiom's step, and
// CheckProof verifies it.  Under R alone a = b, p(a) and ~p(b) saturate
// (no congruence), and the lane must not claim CounterSatisfiable for
// what is a theorem.
static int write_problem(char *tmp, const char *text) {
  int fd = mkstemp(tmp);
  if (fd < 0) {
    return 0;
  }
  FILE *f = fdopen(fd, "w");
  fputs(text, f);
  fclose(f);
  return 1;
}

static void test_original_unit(void) {
  const char *name = "original unit equality";
  char tmp[] = "/tmp/test_atp_original_unit_XXXXXX";
  if (!write_problem(tmp, "cnf(identity,axiom,f(X,X) = X).\n"
                          "cnf(goal,negated_conjecture,f(a,a) != a).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--schedule", "--cores=1"};
  const char *key = "THVM_ATP_PROOF_SHORTEN";
  char *saved = getenv(key) ? strdup(getenv(key)) : NULL;
  unsetenv(key);
  run_proof(tmp, 10, flags, 2, NULL);
  check(strstr(g_out, "inference(cnf_transformation,") != NULL,
        name, "default output retains the conversion chain");
  setenv(key, "1", 1);
  run_proof(tmp, 10, flags, 2, NULL);
  if (saved != NULL) {
    setenv(key, saved, 1);
    free(saved);
  } else {
    unsetenv(key);
  }
  check(strstr(g_out, "SZS status Unsatisfiable") != NULL &&
            strstr(g_out, ", identity)).") != NULL && strstr(g_out, ", goal)).") != NULL &&
            strstr(g_out, "negated_conjecture,") != NULL &&
            strstr(g_out, "inference(cnf_transformation,") == NULL &&
            strstr(g_out, "inference(nnf_transformation,") == NULL,
        name, "cite an unchanged equation and disequation directly by name");
  check_proof_verified(name);
  unlink(tmp);
}

static void test_equality_proxy(void) {
  const char *name = "equality proxy RST";
  char tmp[] = "/tmp/test_atp_ep_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: (p(X) => X = b)).\n"
                          "fof(a2, axiom, p(a)).\n"
                          "fof(a3, axiom, b = c).\n"
                          "fof(goal, conjecture, a = c).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const rst[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                    "--fol-ep=3"};
  run_proof(tmp, 10, rst, 4, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through the proxy:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "fof(eqproxy_def, definition") != NULL &&
            strstr(g_out, "inference(equality_proxy_replacement") != NULL &&
            strstr(g_out, "inference(equality_proxy_axiom") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
  name = "equality proxy R claims no model";
  char tmp2[] = "/tmp/test_atp_ep_XXXXXX";
  if (!write_problem(tmp2, "fof(a1, axiom, a = b).\n"
                           "fof(a2, axiom, p(a)).\n"
                           "fof(goal, conjecture, p(b)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const r[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                  "--fol-ep=1"};
  run_proof(tmp2, 10, r, 4, NULL);
  snprintf(what, sizeof what, "want no CounterSatisfiable:\n%s", g_out);
  check(strstr(g_out, "CounterSatisfiable") == NULL, name, what);
  unlink(tmp2);
}

// Nested equivalences (fol_name_iff): 17 nested <=> over p1..p9, each
// twice, whose NNF would hold 393,214 atoms, are named, and the proof prints
// the definitions and the definition_folding step, which CheckProof
// confirms by unfolding.
static void test_iff_naming(void) {
  const char *name = "nested equivalence naming";
  char tmp[] = "/tmp/test_atp_nm_XXXXXX";
  if (!write_problem(tmp, "fof(goal, conjecture, (p1 <=> (p2 <=> (p3 <=> (p4 <=> (p5 <=> (p6 <=> (p7 <=> (p8 <=> (p9 <=> (p1 <=> (p2 <=> (p3 <=> (p4 <=> (p5 <=> (p6 <=> (p7 <=> (p8 <=> p9)))))))))))))))))).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1"};
  run_proof(tmp, 20, flags, 3, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through named equivalences:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "introduced(definition, [new_symbols(naming, [") != NULL &&
            strstr(g_out, "inference(definition_folding, [status(thm)]") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// Predicate definitions by polarity (fof_pd_records, Vampire's updr on
// the formulas): p occurs only negatively, so its definition keeps
// (q(X) | t(X)) => p(X); then q does, so the definition with the negative
// head ~q(X) on the right keeps the half without the existential, and no
// Skolem function is made.  The proof prints both halves as
// unused_predicate_definition_removal steps, which CheckProof confirms.
static void test_definition_halves(void) {
  const char *name = "predicate definitions by polarity";
  char tmp[] = "/tmp/test_atp_pd_XXXXXX";
  if (!write_problem(tmp, "fof(d1, axiom, ![X]: (~(?[Y]: (r(X,Y) & s(Y))) <=> ~q(X))).\n"
                          "fof(d2, axiom, ![X]: (p(X) <=> (q(X) | t(X)))).\n"
                          "fof(a1, axiom, r(a,b)).\n"
                          "fof(a2, axiom, s(b)).\n"
                          "fof(goal, conjecture, p(a)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  run_proof(tmp, 10, flags, 4, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through both definitions' halves:\n%s", g_out);
  const char *first = strstr(g_out, "inference(unused_predicate_definition_removal");
  check(strstr(g_out, "SZS status Theorem") != NULL && first != NULL &&
            strstr(first + 1, "inference(unused_predicate_definition_removal") != NULL &&
            strstr(g_out, "new_symbols(skolem") == NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);

  // The lane leaves out q(X) => ?[Y]: r(X,Y), and its saturation of the
  // rest still answers: q(a) does not follow.
  const char *sat = "predicate definition half saturation";
  char tmp2[] = "/tmp/test_atp_pd_XXXXXX";
  if (!write_problem(tmp2, "fof(d1, axiom, ![X]: (q(X) <=> ?[Y]: r(X,Y))).\n"
                           "fof(goal, conjecture, q(a)).\n")) {
    check(0, sat, "mkstemp failed");
    return;
  }
  run_proof(tmp2, 10, flags, 4, NULL);
  snprintf(what, sizeof what, "want CounterSatisfiable from the saturation:\n%s", g_out);
  check(strstr(g_out, "SZS status CounterSatisfiable") != NULL, sat, what);
  unlink(tmp2);
}

// General splitting (vpp_gsp, THVM_FOL_GSP=1): p(X,Y) | q(Y,Z) | r(Z,W)
// splits p(X,Y) | sP0(Y) off, then q(Y,Z) | ~sP0(Y) | sP1(Z), leaving
// r(Z,W) | ~sP1(Z).  The proof defines each sP, derives the components
// from their definitions and the remainder from both definitions and the input.
static void test_general_splitting(void) {
  const char *name = "general splitting";
  char tmp[] = "/tmp/test_atp_gsp_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X,Y,Z,W]: (p(X,Y) | q(Y,Z) | r(Z,W))).\n"
                          "fof(a2, axiom, ![Y]: ~p(a,Y)).\n"
                          "fof(a3, axiom, ![Z]: ~q(b,Z)).\n"
                          "fof(goal, conjecture, r(c,d)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  setenv("THVM_FOL_GSP", "1", 1);
  run_proof(tmp, 10, flags, 4, NULL);
  unsetenv("THVM_FOL_GSP");
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through split clauses:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "inference(general_splitting_component") != NULL &&
            strstr(g_out, "inference(general_splitting,") != NULL &&
            strstr(g_out, "new_symbols(naming, [sP") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// The Twee goal transformation (THVM_FOL_TGT=1, Vampire's tgt=ground and
// its sF symbols): the goal's subterms f(a), f(f(a)), g(f(f(a))) and
// g(a) get constants, the second defined over the first.  CheckProof
// confirms each definition; before, the use of sk0 in f(sk0) = sk1 read
// as a second introduction of sk0.
static void test_tgt_nested_definitions(void) {
  const char *name = "goal transformation definitions";
  char tmp[] = "/tmp/test_atp_tgt_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: (p(X) => f(f(X)) = X)).\n"
                          "fof(a2, axiom, p(a)).\n"
                          "fof(goal, conjecture, g(f(f(a))) = g(a)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  setenv("THVM_FOL_TGT", "1", 1);
  run_proof(tmp, 10, flags, 4, NULL);
  unsetenv("THVM_FOL_TGT");
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through nested goal definitions:\n%s", g_out);
  const char *first = strstr(g_out, "introduced(definition");
  check(strstr(g_out, "SZS status Theorem") != NULL && first != NULL &&
            strstr(first + 1, "introduced(definition") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// Whether one line of g_out holds both a and b.
static int out_line_has(const char *a, const char *b) {
  for (const char *l = g_out; *l != '\0';) {
    const char *e = strchr(l, '\n');
    size_t      n = e != NULL ? (size_t)(e - l) : strlen(l);
    const char *x = strstr(l, a), *y = strstr(l, b);
    if (x != NULL && y != NULL && x < l + n && y < l + n) {
      return 1;
    }
    l += n + (e != NULL ? 1u : 0u);
  }
  return 0;
}

// Vampire's preprocessing (tools/atp_cli/vampire_pp.c) in a lane: each
// step that rewrites a clause or introduces a symbol prints a proof step
// over the clause it came from and the definitions it used, and
// CheckProof confirms them (before, the rewritten clauses were cited as
// read from the problem file).  The Twee goal transformation (tgt=ground)
// folds the goal through nested sF definitions; inequality splitting
// (ins=1) names a side of the negated goal by sP; function definition
// elimination (fde=all, also what a lane unfolding definitions runs
// there) unfolds f in the goal.
static void test_vpp_step_proofs(void) {
  static const struct {
    const char *name, *env, *val, *rule, *text;
  } cases[] = {
    {"vpp tgt proof", "THVM_FOL_VTGT", "1", "definition_folding",
     "fof(a1, axiom, ![X]: (p(X) => f(f(X)) = X)).\n"
     "fof(a2, axiom, p(a)).\n"
     "fof(goal, conjecture, g(f(f(a))) = g(a)).\n"},
    {"vpp full tgt proof", "THVM_FOL_VTGT", "2", "definition_folding",
     "fof(a1, axiom, f(a,a) = a).\n"
     "fof(goal, conjecture, ?[X]: (f(X,X) = X)).\n"},
    {"vpp ins proof", "THVM_FOL_INS", "1", "inference(inequality_splitting,",
     "fof(a1, axiom, f(a) = g(b)).\n"
     "fof(a2, axiom, ![X]: g(X) = X).\n"
     "fof(goal, conjecture, f(a) = b).\n"},
    {"vpp fde proof", "THVM_FOL_FDE", "1", "function_definition_unfolding",
     "fof(a1, axiom, ![X]: f(X) = h(X,X)).\n"
     "fof(a2, axiom, ![X]: p(h(X,X))).\n"
     "fof(goal, conjecture, p(f(a))).\n"},
  };
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    char tmp[] = "/tmp/test_atp_vpp_XXXXXX";
    if (!write_problem(tmp, cases[i].text)) {
      check(0, cases[i].name, "mkstemp failed");
      continue;
    }
    setenv(cases[i].env, cases[i].val, 1);
    run_proof(tmp, 10, flags, 4, NULL);
    unsetenv(cases[i].env);
    char what[66000];
    snprintf(what, sizeof what, "want a Theorem with a %s step:\n%s", cases[i].rule, g_out);
    check(strstr(g_out, "SZS status Theorem") != NULL &&
              out_line_has(cases[i].rule, "[status(thm)]"),
          cases[i].name, what);
    check_proof_verified(cases[i].name);
    unlink(tmp);
  }
}

// k occurs twice in a1 and twice in a2. Goal guessing counts formulas,
// so the Twee transformation folds a1 only when the limit reaches two.
static void test_lane_goal_guessing(void) {
  const char *name = "lane goal guessing";
  char tmp[] = "/tmp/test_atp_gtg_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, r(k, k, f(f(a)))).\n"
                          "fof(a2, axiom, ![Y]: (r(k,k,Y) => q(Y))).\n"
                          "fof(goal, conjecture, q(f(f(a)))).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  char what[66000];
  setenv("THVM_FOL_VTGT", "1", 1);
  const char *const modes[] = {"0", "4", "4", "5"};
  const char *const limits[] = {"2", "1", "2", "2"};
  for (u32 i = 0; i < sizeof modes / sizeof modes[0]; i++) {
    setenv("THVM_FOL_GTG", modes[i], 1);
    setenv("THVM_FOL_GTGL", limits[i], 1);
    run_proof(tmp, 10, flags, 4, NULL);
    int folded = out_line_has("r(k,", "definition_folding");
    snprintf(what, sizeof what, "gtg=%s gtgl=%s should prove the goal with a1 %sfolded\n%s",
             modes[i], limits[i], i == 2 ? "" : "not ", g_out);
    check(strstr(g_out, "SZS status Theorem") != NULL &&
          strstr(g_out, "% SZS output end") != NULL && folded == (i == 2), name, what);
    check_proof_verified(name);
  }
  unsetenv("THVM_FOL_GTG");
  unsetenv("THVM_FOL_GTGL");
  unsetenv("THVM_FOL_VTGT");
  unlink(tmp);
}

// The witness for Y depends on A and X but not on E: its Skolem function
// takes two arguments, and CheckProof replays that Skolemization.
static void test_tight_skolem_proof(void) {
  const char *name = "Skolem function over the scope's variables";
  char tmp[] = "/tmp/test_atp_tsk_XXXXXX";
  if (!write_problem(tmp, "fof(a, axiom, ![A,E]: (p(A,E) => ![X]: (m(X,E) => "
                          "?[Y]: (m(Y,A) & m(X,Y))))).\n"
                          "fof(b, axiom, p(a,e)).\n"
                          "fof(c, axiom, m(x,e)).\n"
                          "fof(goal, conjecture, ?[Y]: (m(Y,a) & m(x,Y))).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  run_proof(tmp, 10, flags, 4, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through a two-argument Skolem function:\n%s",
           g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "new_symbols(skolem, [sk") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// a1's disjunction of three conjunctions would distribute to 27 clauses,
// past the naming threshold 8: the clausifier names two of them
// (fol_pg_extract_clauses), and CheckProof replays that CNF.
static void test_definitional_cnf_proof(void) {
  const char *name = "definitional CNF";
  char tmp[] = "/tmp/test_atp_dcnf_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: ((p1(X) & p2(X) & p3(X)) | "
                          "(q1(X) & q2(X) & q3(X)) | (r1(X) & r2(X) & r3(X)))).\n"
                          "fof(a2, axiom, ~p1(a)).\n"
                          "fof(a3, axiom, ~q2(a)).\n"
                          "fof(goal, conjecture, r3(a)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  run_proof(tmp, 10, flags, 4, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through named subformulas:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "new_symbols(definition, [def") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// Vampire's naming (fol_name_vampire, THVM_ATP_FOF_VNM=1) at threshold 2:
// a1's disjunction names both conjunctions (one-way definitions), a2's
// equivalence both of its sides (equivalences).  The proof folds the
// record's ENNF into the names, keeps the needed half of each one-way
// definition, and CheckProof confirms every step.
static void test_vampire_naming(void) {
  const char *name = "Vampire naming";
  char tmp[] = "/tmp/test_atp_vnm_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: (p(X) | (q1(X) & q2(X) & q3(X)) | "
                          "(r1(X) & r2(X) & r3(X)))).\n"
                          "fof(a2, axiom, ![X]: ((a(X) | b(X)) <=> (c(X) & (d(X) | e(X))))).\n"
                          "fof(a3, axiom, ~p(k)).\n"
                          "fof(a4, axiom, ~r2(k)).\n"
                          "fof(a5, axiom, a(k)).\n"
                          "fof(goal, conjecture, q3(k) & c(k)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  setenv("THVM_ATP_FOF_VNM", "1", 1);
  setenv("THVM_ATP_FOF_NM", "2", 1);
  run_proof(tmp, 10, flags, 4, NULL);
  unsetenv("THVM_ATP_FOF_VNM");
  unsetenv("THVM_ATP_FOF_NM");
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through named subformulas:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "inference(ennf_transformation") != NULL &&
            strstr(g_out, "inference(definition_folding") != NULL &&
            strstr(g_out, "inference(definition_half") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// Vampire's NewCNF (fol_name_newcnf, THVM_ATP_FOF_VNM=2) at threshold 2:
// a1's last conjunction sits in three clauses of the expansion and is
// named one way, a2's right side in three clauses of both polarities and
// is named by an equivalence.  The named pieces are distributed, and
// CheckProof confirms the folding, the kept half and every CNF step.
static void test_newcnf_naming(void) {
  const char *name = "NewCNF naming";
  char tmp[] = "/tmp/test_atp_ncnf_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: (p(X) | (q1(X) & q2(X) & q3(X)) | "
                          "(r1(X) & r2(X) & r3(X)))).\n"
                          "fof(a2, axiom, ![X]: ((a(X) | b(X)) <=> (c(X) & (d(X) | e(X))))).\n"
                          "fof(a3, axiom, ~p(k)).\n"
                          "fof(a4, axiom, ~r2(k)).\n"
                          "fof(a5, axiom, a(k)).\n"
                          "fof(goal, conjecture, q3(k) & c(k)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fmb=0"};
  setenv("THVM_ATP_FOF_VNM", "2", 1);
  setenv("THVM_ATP_FOF_NM", "2", 1);
  run_proof(tmp, 10, flags, 4, NULL);
  unsetenv("THVM_ATP_FOF_VNM");
  unsetenv("THVM_ATP_FOF_NM");
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem through NewCNF's names:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "inference(ennf_transformation") != NULL &&
            strstr(g_out, "inference(definition_folding") != NULL,
        name, what);
  check_proof_verified(name);
  unlink(tmp);
}

// Pure predicates (fof_updr, Vampire's updr at the clause level): s is
// pure, then p, then r, so only a != b is left, and the lane's saturation
// of it claims CounterSatisfiable.  Without the cascade the clause
// s(X) | ~p(X) | p(f(X)) and p(a) saturate without end.
static void test_updr_saturation(void) {
  const char *name = "pure predicate cascade";
  char tmp[] = "/tmp/test_atp_updr_XXXXXX";
  if (!write_problem(tmp, "fof(a1, axiom, ![X]: (s(X) | ~p(X) | p(f(X)))).\n"
                          "fof(a2, axiom, p(a)).\n"
                          "fof(a3, axiom, a != b).\n"
                          "fof(goal, conjecture, r(b)).\n")) {
    check(0, name, "mkstemp failed");
    return;
  }
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=env", "--fol-sup=1",
                                      "--fol-select=1", "--fmb=0"};
  run_proof(tmp, 10, flags, 5, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want CounterSatisfiable from the saturation:\n%s", g_out);
  check(strstr(g_out, "SZS status CounterSatisfiable") != NULL, name, what);
  unlink(tmp);
}

// A clause's $false literal is false: the clausal lane alone (sup-vamp's
// vamp-n10 attempt) proves truth_iff_false.p, whose axiom clausifies to
// ~ok(triple(U,V,bad)) | $false, and CheckProof verifies the proof.
static void test_truth_constant_literal(void) {
  const char *name = "truth_iff_false.p --fof-sup-only=vamp-n10";
  char path[1024];
  data_path("fof/truth_iff_false.p", path, sizeof path);
  static const char *const flags[] = {"--fof-sup=1", "--fof-sup-only=vamp-n10"};
  run_proof(path, 10, flags, 2, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want a Theorem with a proof:\n%s", g_out);
  check(strstr(g_out, "SZS status Theorem") != NULL &&
            strstr(g_out, "SZS output end Proof") != NULL,
        name, what);
  check_proof_verified(name);
}

static void test_quantified_nnf(void) {
  thvm_init();
  Term x = term_new_fvr(0);
  Term y = term_new_fvr(1);
  Term z = term_new_fvr(2);
  Term px = term_new_ctr(PC_LAB_BASE, &x, 1);
  Term py = term_new_ctr(PC_LAB_BASE, &y, 1);
  Term pz = term_new_ctr(PC_LAB_BASE, &z, 1);
  Term q = term_new_ctr(PC_LAB_BASE + 1, NULL, 0);
  Term parent = fol_mk_iff(fol_mk_all(x, px), q);
  Term second = fol_mk_or(fol_mk_all(z, pz), fol_mk_not(q));
  Term normal = fol_mk_and(fol_mk_or(fol_mk_ex(y, fol_mk_not(py)), q), second);
  Term forged = fol_mk_and(fol_mk_or(fol_mk_all(y, fol_mk_not(py)), q), second);
  check(fol_nnf_bounded(parent, 1) == 0, "quantified NNF",
        "normalization stops when it runs out of tasks");
  check(pc_nnf_step_matches(parent, normal), "quantified NNF",
        "each copy has its own binder");
  check(!pc_nnf_step_matches(parent, forged), "quantified NNF",
        "negating a universal requires an existential");
  check(!pc_alpha_eq(fol_mk_all(x, fol_mk_ex(x, px)),
                     fol_mk_all(y, fol_mk_ex(z, py))),
        "alpha equivalence", "a shadowed variable cannot refer to an outer binder");
  check(!pc_alpha_eq(fol_mk_all(x, py), fol_mk_all(z, pz)),
        "alpha equivalence", "a free variable cannot match a bound one");
}

// A premise-free theory(equality) step, Vampire's acc=on conflict: a
// ground clause CheckProof confirms by congruence closure on its negated
// literals (pc_cc_valid), and an invalid one it does not.
static void test_congruence_closure_step(void) {
  thvm_init();
  Term a = term_new_ctr(PC_LAB_BASE, NULL, 0);
  Term b = term_new_ctr(PC_LAB_BASE + 1, NULL, 0);
  Term c = term_new_ctr(PC_LAB_BASE + 2, NULL, 0);
  Term d = term_new_ctr(PC_LAB_BASE + 3, NULL, 0);
  Term fa = term_new_ctr(PC_LAB_BASE + 4, &a, 1);
  Term fb = term_new_ctr(PC_LAB_BASE + 4, &b, 1);
  Term fc = term_new_ctr(PC_LAB_BASE + 4, &c, 1);
  Term pa = term_new_ctr(PC_LAB_BASE + 5, &a, 1);
  Term pb = term_new_ctr(PC_LAB_BASE + 5, &b, 1);
  Term ab[2] = { a, b }, cfa[2] = { c, fa }, dfb[2] = { d, fb }, cd[2] = { c, d };
  Term fafc[2] = { fa, fc };
  Term eab = term_new_ctr(PC_LAB_EQ, ab, 2);
  Term ecfa = term_new_ctr(PC_LAB_EQ, cfa, 2);
  Term edfb = term_new_ctr(PC_LAB_EQ, dfb, 2);
  Term ecd = term_new_ctr(PC_LAB_EQ, cd, 2);
  Term efafc = term_new_ctr(PC_LAB_EQ, fafc, 2);
  Term chain = fol_mk_or(fol_mk_not(eab),
                         fol_mk_or(fol_mk_not(ecfa), fol_mk_or(fol_mk_not(edfb), ecd)));
  check(pc_cc_valid(chain), "congruence closure step", "a != b | c != f(a) | d != f(b) | c = d");
  Term pred = fol_mk_or(fol_mk_not(eab), fol_mk_or(fol_mk_not(pa), pb));
  check(pc_cc_valid(pred), "congruence closure step", "a != b | ~p(a) | p(b)");
  Term wrong = fol_mk_or(fol_mk_not(eab), efafc);
  check(!pc_cc_valid(wrong), "congruence closure step", "a != b | f(a) = f(c) is no theorem");
}

static void test_structural_skolemization(void) {
  PcParse scope;
  Term parent = pc_parse_read("?[A]:(p(A) & ![X]:?[Y]:(q(A,X,Y) & r(Y)))", &scope);
  Term valid = pc_parse_read("![Z]:(p(w) & (q(w,Z,h(Z)) & r(h(Z))))", &scope);
  Term missing_arg = pc_parse_read("![Z]:(p(w) & (q(w,Z,h) & r(h)))", &scope);
  Term wrong_matrix = pc_parse_read("![Z]:(p(w) & (q(w,Z,h(Z)) | r(h(Z))))", &scope);
  u32 names[] = {pc_lookup("w"), pc_lookup("h")};
  check(pc_skolem_step_matches(parent, valid, names, 2u), "Skolemization",
        "nested witnesses keep their universal dependencies");
  check(!pc_skolem_step_matches(parent, missing_arg, names, 2u), "Skolemization",
        "a function argument cannot be dropped");
  check(!pc_skolem_step_matches(parent, wrong_matrix, names, 2u), "Skolemization",
        "the matrix must match the reconstructed formula");

  Term independent = pc_parse_read("(?[X]:p(X)) & (?[Y]:r(Y))", &scope);
  Term joined = pc_parse_read("p(w) & r(w)", &scope);
  u32 repeated[] = {names[0], names[0]};
  check(!pc_skolem_step_matches(independent, joined, repeated, 2u), "Skolemization",
        "independent witnesses require distinct symbols");
  Term existing = pc_parse_read("p(w) & (?[Y]:r(Y))", &scope);
  check(!pc_skolem_step_matches(existing, joined, names, 1u), "Skolemization",
        "a witness cannot reuse a symbol in its parent");

  // FindProof's clausifier (fol_skolemize_min) passes a witness only the
  // universals its scope uses: g(A,X) and not g(A,E,X).
  Term scoped = pc_parse_read("![A,E,X]:(~p(A,E) | (~m(X,E) | ?[Y]:(m(Y,A) & m(X,Y))))", &scope);
  Term tight = pc_parse_read("![A,E,X]:(~p(A,E) | (~m(X,E) | (m(g(A,X),A) & m(X,g(A,X)))))",
                             &scope);
  Term loose = pc_parse_read(
      "![A,E,X]:(~p(A,E) | (~m(X,E) | (m(g(A,E,X),A) & m(X,g(A,E,X)))))", &scope);
  Term short_by_one = pc_parse_read("![A,E,X]:(~p(A,E) | (~m(X,E) | (m(g(X),A) & m(X,g(X)))))",
                                    &scope);
  u32 g_name[] = {pc_lookup("g")};
  check(pc_skolem_step_matches(scoped, tight, g_name, 1u), "Skolemization",
        "a witness over the universals its scope uses");
  check(pc_skolem_step_matches(scoped, loose, g_name, 1u), "Skolemization",
        "a witness over every enclosing universal");
  check(!pc_skolem_step_matches(scoped, short_by_one, g_name, 1u), "Skolemization",
        "a witness cannot drop a universal its scope uses");
  Term reordered = pc_parse_read(
      "![X,A,E]:(~p(A,E) | (~m(X,E) | (m(g(A,X),A) & m(X,g(A,X)))))", &scope);
  check(pc_skolem_step_matches(scoped, reordered, g_name, 1u), "Skolemization",
        "the conclusion's universal prefix may come in any order");
}

static void test_split_conflict(void) {
  const char *name = "THF cited split conflict";
  enum { NAMES = 40 };
  char proof[8192];
  int offset = snprintf(proof, sizeof proof, "cnf(a0,plain,s0).\n");
  for (int i = 1; i < NAMES; i++) {
    offset += snprintf(proof + offset, sizeof proof - (size_t)offset,
                       "cnf(a%d,plain,(~s%d | s%d)).\n", i, i - 1, i);
  }
  snprintf(proof + offset, sizeof proof - (size_t)offset,
           "cnf(a%d,plain,~s%d).\n", NAMES, NAMES - 1);
  pc_parse_all(proof);
  pc_index_steps();
  pc_sym_index_build();
  pc_thf_reset_avatar();
  PcThfSplitNames splits = {.size = pc_nsyms, .count = NAMES};
  splits.owner = calloc((size_t)splits.size + 1u, sizeof *splits.owner);
  int parents[NAMES + 1];
  PcStep close = {.par = parents, .n_parents = NAMES + 1};
  int ok = pc_nstep == NAMES + 1 && splits.owner != NULL;
  for (int i = 0; ok && i <= NAMES; i++) {
    parents[i] = i;
    strcpy(pc_steps[i].rule_name, "avatar_split_clause");
    if (i < NAMES) {
      char symbol[16];
      snprintf(symbol, sizeof symbol, "s%d", i);
      int ix = pc_ix_of(pc_lookup(symbol));
      ok = ix >= 0 && ix < splits.size;
      if (ok) {
        splits.owner[ix] = i + 1;
        pc_thf_avatar_scope.avatar[i] = 1u;
      }
    }
  }
  check(ok && pc_thf_final_conflict(&splits, &close), name, "close a long implication chain");
  if (ok) {
    close.n_parents--;
    check(!pc_thf_final_conflict(&splits, &close), name, "ignore the uncited negative unit");
    close.n_parents++;
    pc_thf_avatar_scope.avatar[7] = 0u;
    check(!pc_thf_final_conflict(&splits, &close), name, "refuse an unauthenticated split");
    pc_thf_avatar_scope.avatar[7] = 1u;
    strcpy(pc_steps[7].rule_name, "resolution");
    check(!pc_thf_final_conflict(&splits, &close), name, "require an eligible source clause");
  }
  free(splits.owner);
  pc_thf_reset_avatar();
  pc_parse_all("");
}

static void test_definition_reparse(void) {
  const char *name = "definition replay across parses";
  // Identical record counts, parent indices and allocated step table.
  char proof[] =
    "fof(f,axiom,![X] : (p(X) | q | r | ((t(X) | $false) & s(X) & a1 & a2 & a3 & a4 & a5 & a6 & a7))).\n"
    "cnf(d,plain,(def8(X) | p(X) | q | r),inference(cnf_transformation,"
    "[status(esa),new_symbols(definition,[def8])],[f])).\n"
    "cnf(e,plain,(t(Y) | $false | ~def8(Y)),inference(cnf_transformation,[status(esa)],[f])).\n";
  char *literal = strstr(proof, "t(Y)");
  for (int pass = 0; pass < 3; pass++) {
    *literal = pass == 1 ? 'p' : 't';
    pc_parse_all(proof);
    pc_index_steps();
    pc_sym_index_build();
    check(pc_nstep == 3 && pc_defcnf_group_matches(1) == (pass != 1) &&
          pc_defcnf_group_matches(2) == (pass != 1), name,
          pass == 1 ? "discard the previous positive verdict" : "accept the original group");
  }
  pc_parse_all("");
}

static void test_structural_cnf(void) {
  PcParse scope;
  Term parent = pc_parse_read("![X,Y,Z]:((p(X) | s(Y)) | (q(X,Y) & r(Y,Z)))", &scope);
  Term first = pc_parse_read("(p(U) | s(V)) | q(U,V)", &scope);
  Term second = pc_parse_read("p(U) | (s(V) | r(V,W))", &scope);
  Term changed = pc_parse_read("p(U) | (s(V) | r(U,W))", &scope);
  Term quantified = pc_parse_read("![X]:(p(X) | ?[Y]:q(Y))", &scope);
  Term invented = pc_parse_read("p(U) | q(U)", &scope);
  check(pc_cnf_step_matches(parent, first), "CNF distribution",
        "the first conjunct supplies its clause");
  check(pc_cnf_step_matches(parent, second), "CNF distribution",
        "the second conjunct supplies its clause with renamed variables");
  check(!pc_cnf_step_matches(parent, changed), "CNF distribution",
        "all literals must use the same variable renaming");
  check(!pc_cnf_step_matches(quantified, invented), "CNF distribution",
        "an existential under a connective cannot be distributed as a universal");

  // One implication into 200 conjuncts (BIO004+1's records): 200 clauses.
  static char wide[8192];
  size_t o = (size_t)snprintf(wide, sizeof wide, "![X]:(~a(X) | (c0(X)");
  for (int i = 1; i < 200; i++) {
    o += (size_t)snprintf(wide + o, sizeof wide - o, " & c%d(X)", i);
  }
  snprintf(wide + o, sizeof wide - o, "))");
  Term wide_parent = pc_parse_read(wide, &scope);
  check(pc_cnf_step_matches(wide_parent, pc_parse_read("~a(U) | c157(U)", &scope)),
        "CNF distribution", "a record of 200 clauses supplies each of them");
  check(!pc_cnf_step_matches(wide_parent, pc_parse_read("~a(U) | c200(U)", &scope)),
        "CNF distribution", "a clause outside the record's 200 is not one of them");
}

static int proof_abort(void) {
  return 1;
}

static int write_completion(AtpState *state, const PrProblem *pr,
                            CompletionProofOptions options, char **proof) {
  size_t len = 0;
  FILE *out = open_memstream(proof, &len);
  if (out == NULL) {
    return 0;
  }
  int ok = completion_write_proof(out, state, pr, options);
  return fclose(out) == 0 && ok;
}

static void test_completion_writer(void) {
  const char *name = "completion proof writer";
  const char *text = "SIGNATURE     a: -> ANY\n"
                     "              f: ANY -> ANY\n"
                     "ORDERING      KBO\n"
                     "              f > a\n"
                     "VARIABLES     X: ANY\n"
                     "EQUATIONS     f(X) = X\n"
                     "CONCLUSION    f(f(a)) = a\n";
  PrProblem pr;
  pr_load_header("input", text, &pr);
  pr_load_terms(&pr, text);
  KboConfig ordering = {pr.weights, pr.precedence, pr.n_syms + PR_LABEL_BASE, 1u};
  AtpState *state = thvm_atp_init(&ordering, 100u);
  check(state != NULL, name, "create completion state");
  if (state == NULL) {
    return;
  }
  state->trace_pack = 1u;
  thvm_atp_add_equation(state, pr.eq_l[0], pr.eq_r[0]);
  thvm_atp_set_goal(state, pr.goal_l, pr.goal_r);
  check(thvm_atp_run(state) == ATP_PROVED, name, "completion proves the goal");
  CompletionProofOptions options = {.path = "input", .resolve_deep = 1};
  char *first = NULL, *rejected = NULL, *again = NULL;
  check(write_completion(state, &pr, options, &first) && strstr(first, "$false") != NULL,
        name, "write a refutation to the caller's stream");
  options.shorten = 1;
  char *shorter = NULL;
  check(write_completion(state, &pr, options, &shorter) &&
            strstr(shorter, "inference(orient,") == NULL &&
            strstr(shorter, "inference(rw,") != NULL &&
            strstr(shorter, "contradiction_0, plain, $false") != NULL,
        name, "shorten the packed trace and retain the closing rewrites");
  check(shorter && strstr(shorter, "inference(resolution, [status(thm)], [g0_0, t") &&
            !strstr(shorter, "cnf(g0_1,"),
        name, "resolve f(a) != a directly and retain the inner rewrite of f(f(a))");
  free(shorter);
  options.require_sources = 1;
  check(!write_completion(state, &pr, options, &rejected) && g_cli_n_unjust > 0u,
        name, "reject an encoded proof with missing provenance");
  free(rejected);
  rejected = NULL;
  options.require_sources = 0;
  options.abort_requested = proof_abort;
  check(!write_completion(state, &pr, options, &rejected), name, "honor cancellation");
  free(rejected);
  options.abort_requested = NULL;
  options.shorten = 0;
  check(write_completion(state, &pr, options, &again) && first != NULL && strcmp(first, again) == 0,
        name, "repeat the proof after refusal and cancellation");
  free(again);
  free(first);
  thvm_atp_free(state);
}

static void test_completion_citations(void) {
  const char *name = "short completion citations";
  const char *text = "SIGNATURE     a: -> ANY\n"
                     "              f: ANY -> ANY\n"
                     "ORDERING      KBO\n"
                     "              f > a\n"
                     "VARIABLES     X: ANY\n"
                     "EQUATIONS     f(X) = X\n"
                     "CONCLUSION    f(a) = a\n";
  PrProblem pr;
  pr_load_header("input", text, &pr);
  pr_load_terms(&pr, text);
  KboConfig ordering = {pr.weights, pr.precedence, pr.n_syms + PR_LABEL_BASE, 1u};
  AtpState *state = thvm_atp_init(&ordering, 100u);
  check(state != NULL, name, "create completion state");
  if (state == NULL) {
    return;
  }
  u32 ax = atp_trace_push(state, TRACE_AXIOM, ATP_TRACE_NONE, ATP_TRACE_NONE,
                          pr.eq_l[0], pr.eq_r[0]);
  u32 rev = atp_trace_push(state, TRACE_ORIENT, ax, ATP_TRACE_NONE, pr.eq_r[0], pr.eq_l[0]);
  u32 same = atp_trace_push(state, TRACE_SIMPLIFY, rev, ATP_TRACE_NONE, pr.eq_l[0], pr.eq_r[0]);
  u32 inst = atp_trace_push(state, TRACE_FVI, same, ATP_TRACE_NONE, pr.goal_l, pr.goal_r);
  Term fa = pr.goal_l, a = pr.goal_r, ffa = term_new_ctr(term_ext(fa), &fa, 1u);
  u32 both = atp_trace_push(state, TRACE_FVI, ax, ATP_TRACE_NONE, ffa, fa);
  u32 nested = atp_trace_push(state, TRACE_AXIOM, ATP_TRACE_NONE, ATP_TRACE_NONE, ffa, a);
  char *proof = NULL;
  size_t len = 0;
  FILE *out = open_memstream(&proof, &len);
  u8 *printed = calloc(state->n_trace, 1u);
  check(out != NULL && printed != NULL && inst != ATP_TRACE_NONE, name, "prepare a trace");
  if (out != NULL && printed != NULL && inst != ATP_TRACE_NONE) {
    g_completion_proof = (CompletionProofOptions){.path = "input", .shorten = 1};
    cli_tp_cache_reset(state);
    AtpRederiveStep parallel[] = {{fa, fa, ax}, {fa, a, ax}};
    AtpRederiveStep serial[] = {{fa, a, ax}, {a, a, ax}};
    double end = cli_wall_now() + 2.0;
    check(cli_short_steps(state, both, parallel, 2u, 0.0) == 2u && parallel[0].r == fa,
          name, "keep a completion chain after expiry");
    check(cli_short_steps(state, both, parallel, 2u, end) == 1u &&
              parallel[0].l == fa && parallel[0].r == a && parallel[0].eq == ax,
          name, "combine disjoint demodulations on opposite sides in completion");
    check(cli_short_steps(state, nested, serial, 2u, end) == 2u &&
              serial[0].l == fa && serial[1].l == a,
          name, "keep nested demodulations in separate completion links");
    AtpProofStep join[] = {
      {.side = 0u, .before = ffa, .after = fa},
      {.side = 0u, .before = fa, .after = a},
      {.side = 1u, .before = fa, .after = a}
    };
    u32 rules[] = {ax, ax, ax};
    Term mid[] = {0, 0, 0};
    AtpRederiveStep path[CLI_UNIT_STEPS];
    check(cli_short_goal(state, ffa, fa, join, 3u, rules, mid, path, end) == 1u &&
              path[0].l == fa && path[0].r == fa && path[0].eq == ax,
          name, "meet at the original right side before both sides reach normal form");
    check(cli_short_goal(state, ffa, fa, join, 3u, rules, mid, path, 0.0) == 3u,
          name, "keep goal steps after expiry");
    rules[1] = ATP_TRACE_NONE;
    check(cli_short_goal(state, ffa, fa, join, 3u, rules, mid, path, end) == 3u,
          name, "do not hide an unresolved goal step");
    rules[1] = ax;
    mid[1] = fa;
    check(cli_short_goal(state, ffa, fa, join, 3u, rules, mid, path, end) == 3u,
          name, "preserve midpoint splits in the goal");
    mid[1] = 0;
    join[1].before = ffa;
    check(cli_short_goal(state, ffa, fa, join, 3u, rules, mid, path, end) == 3u,
          name, "a discontinuous chain cannot justify an earlier meeting point");
    Term ga = term_new_ctr(PC_LAB_BASE + 10u, &a, 1u);
    Term gfa = term_new_ctr(PC_LAB_BASE + 10u, &fa, 1u);
    Term fga = term_new_ctr(term_ext(fa), &ga, 1u);
    AtpProofStep across[] = {
      {.side = 1u, .before = gfa, .after = ga},
      {.side = 0u, .before = fga, .after = ga}
    };
    check(cli_short_goal(state, fga, gfa, across, 2u, rules, mid, path, end) == 1u &&
              path[0].l == ga && path[0].r == ga && path[0].eq == ax,
          name, "one negative unit link rewrites disjoint occurrences on both sides");
    check(cli_emit_trace(out, state, &pr, inst, printed) == inst &&
              cli_emit_trace(out, state, &pr, same, printed) == ax,
          name, "only pure renamings and reversals share their parent's identity");
    Term ha = term_new_ctr(PC_LAB_BASE + 11u, &a, 1u);
    Term fha = term_new_ctr(term_ext(fa), &ha, 1u);
    u32 g = atp_trace_push(state, TRACE_AXIOM, ATP_TRACE_NONE, ATP_TRACE_NONE, ga, a);
    u32 h = atp_trace_push(state, TRACE_AXIOM, ATP_TRACE_NONE, ATP_TRACE_NONE, ha, a);
    u32 fork = atp_trace_push(state, TRACE_AXIOM, ATP_TRACE_NONE, ATP_TRACE_NONE, fga, fha);
    cli_tp_cache_reset(state);
    AtpProofStep apart[] = {
      {.side = 0u, .before = fga, .after = ga},
      {.side = 0u, .before = ga, .after = a},
      {.side = 1u, .before = fha, .after = ha},
      {.side = 1u, .before = ha, .after = a}
    };
    u32  separate[] = {ax, g, ax, h};
    Term whole[4] = {0};
    check(cli_short_goal(state, fga, fha, apart, 4u, separate, whole, path, end) == 3u &&
              path[0].l == ga && path[0].r == ha && path[0].eq == ax &&
              path[2].l == a && path[2].r == a,
          name, "align two uses of f(X) = X separated by a left-only rewrite");
    AtpRederiveStep split[] = {{ga, fha, ax}, {a, fha, g}, {a, ha, ax}, {a, a, h}};
    check(cli_short_steps(state, fork, split, 4u, 0.0) == 4u &&
              split[0].r == fha && split[1].l == a && split[2].eq == ax,
          name, "leave both projections intact after the shortening deadline");
    check(cli_short_steps(state, fork, split, 4u, end) == 3u &&
              split[0].eq == ax && split[0].l == ga && split[0].r == ha &&
              split[2].l == a && split[2].r == a,
          name, "align separated rewrites in a positive completion chain");
    AtpRederiveStep opposite[] = {{ga, ha, ax}, {a, ha, g}, {a, fha, ax}};
    AtpRederiveStep source = {fga, ha, ATP_TRACE_NONE};
    check(cli_short_path(state, source, opposite, 3u, end) == 3u &&
              opposite[0].l == ga && opposite[0].r == ha && opposite[2].r == fha,
          name, "keep opposite orientations of a shared rule separate");
    completion_proof_reset(state);
  }
  if (out != NULL) {
    fclose(out);
  }
  char cite[80];
  snprintf(cite, sizeof cite, "inference(instantiate, [status(thm)], [t%u])", ax);
  check(proof != NULL && strstr(proof, cite) != NULL && strstr(proof, "inference(orient,") == NULL &&
            strstr(proof, "inference(rw,") == NULL,
        name, "keep a proper substitution with a direct citation to its source");
  free(printed);
  free(proof);
  proof = NULL;
  len = 0u;
  printed = calloc(state->n_trace, 1u);
  out = open_memstream(&proof, &len);
  if (out && printed) {
    g_completion_proof = (CompletionProofOptions){.path = "input"};
    cli_tp_cache_reset(state);
    cli_emit_trace(out, state, &pr, inst, printed);
    completion_proof_reset(state);
  }
  if (out) {
    fclose(out);
  }
  snprintf(cite, sizeof cite, "inference(step, [status(thm)], [t%u])", same);
  check(proof && strstr(proof, cite) && !strstr(proof, "inference(instantiate,"),
        name, "keep the original citation and spelling with shortening off");
  free(printed);
  free(proof);
  thvm_atp_free(state);
}

static char *completion_slice_example(Term a, Term b, Term fa, Term fb, Term fx, Term x,
                                      int shared, int expire, int malformed) {
  char *proof = NULL;
  size_t len = 0;
  FILE *dest = open_memstream(&proof, &len);
  if (!dest) {
    return NULL;
  }
  FILE *out = cli_slice_begin(dest);
  cli_slice_mark(out, fx, x, 0, CLI_SLICE_KEEP);
  fputs("cnf(t1, axiom, f(X) = X, file('input')).\n", out);
  cli_slice_mark(out, fa, fb, 0, CLI_SLICE_KEEP);
  fputs("cnf(t2, axiom, f(a) = f(b), file('input')).\n", out);
  cli_slice_mark(out, a, fb, 0, CLI_SLICE_OTHER);
  fputs("cnf(t3, plain, a = f(b), inference(cp, [status(thm)], [t1, t2])).\n", out);
  cli_slice_mark(out, a, b, 0, CLI_SLICE_RW);
  fputs("cnf(t4, plain, a = b, inference(rw, [status(thm)], [t3, t1])).\n", out);
  if (shared) {
    fputs("cnf(t5, plain, f(b) = a, inference(orient, [status(thm)], [t3])).\n", out);
  }
  if (malformed) {
    fputs("unrecognized record\n", out);
  }
  fputs("cnf(goal_0, negated_conjecture, a != b, file('input')).\n"
        "cnf(contradiction_0, plain, $false, inference(resolution, [status(thm)], [goal_0, t4])).\n", out);
  int ok = cli_slice_finish(dest, expire ? 0.0 : cli_wall_now() + 2.0);
  if (fclose(dest) || !ok) {
    free(proof);
    return NULL;
  }
  return proof;
}

static int completion_slice_filter(Term a, Term b, Term fa, Term fb, Term fx, Term x) {
  Term y = term_new_fvr(1u);
  Term xx = term_new_ctr(PC_LAB_BASE + 4u, (Term[]){x, x}, 2u);
  Term ab = term_new_ctr(PC_LAB_BASE + 4u, (Term[]){a, b}, 2u);
  Term xy = term_new_ctr(PC_LAB_BASE + 4u, (Term[]){x, y}, 2u);
  Term terms[] = {a, b, x, y, fa, fb, fx, xx, ab, xy};
  enum { N = sizeof terms / sizeof *terms };
  CliSliceStep pair[N * N];
  for (int i = 0; i < N * N; i++) {
    pair[i] = (CliSliceStep){.l = terms[i / N], .r = terms[i % N]};
    cli_slice_measure(pair + i);
    lo_slice_sizes(pair + i);
  }
  for (int i = 0; i < N * N; i++) {
    for (int j = 0; j < N * N; j++) {
      for (int k = 0; k < N * N; k++) {
        const CliSliceStep *rule = pair + i, *src = pair + j, *dst = pair + k;
        if (cli_slice_rewrite(rule, src, dst) !=
            pc_demod_eq(rule->l, rule->r, src->l, src->r, dst->l, dst->r)) {
          return 0;
        }
      }
    }
  }
  return 1;
}

static void test_completion_slice(void) {
  const char *name = "completion proof slicing";
  Term a = term_new_ctr(PC_LAB_BASE + 1u, NULL, 0u);
  Term b = term_new_ctr(PC_LAB_BASE + 2u, NULL, 0u);
  Term x = term_new_fvr(0u);
  Term fa = term_new_ctr(PC_LAB_BASE + 3u, &a, 1u);
  Term fb = term_new_ctr(PC_LAB_BASE + 3u, &b, 1u);
  Term fx = term_new_ctr(PC_LAB_BASE + 3u, &x, 1u);
  u64 mark = HEAP_NEXT;
  char *out = completion_slice_example(a, b, fa, fb, fx, x, 0, 0, 0);
  check(out && !strstr(out, "cnf(t3,") &&
            strstr(out, "cnf(t4, plain, a = b, inference(rw, [status(thm)], [t2, t1]))") &&
            strstr(out, "[goal_0, t4]") && mark == HEAP_NEXT,
        name, "combine two rewrites and drop the last citation to their intermediate");
  free(out);
  out = completion_slice_example(a, b, fa, fb, fx, x, 1, 0, 0);
  check(out && strstr(out, "cnf(t3,") && strstr(out, "[t3, t1]") && strstr(out, "cnf(t5,"),
        name, "an independently cited intermediate must stay available");
  free(out);
  out = completion_slice_example(a, b, fa, fb, fx, x, 0, 1, 0);
  check(out && strstr(out, "cnf(t3,") && strstr(out, "[t3, t1]"),
        name, "keep the unmodified proof after the deadline");
  free(out);
  out = completion_slice_example(a, b, fa, fb, fx, x, 0, 0, 1);
  check(out && strstr(out, "cnf(t3,") && strstr(out, "unrecognized record"),
        name, "an unrecognized record leaves every citation intact");
  free(out);
  CliSliceStep v[] = {
    {0},
    {.l = fx, .r = x, .kind = CLI_SLICE_OTHER},
    {.l = fa, .r = a, .users = 1u},
    {.l = fa, .r = a, .negative = 1u, .users = 1u},
    {.a = 3u, .b = 2u, .negative = 1u, .users = 1u, .kind = CLI_SLICE_RW},
    {.a = 4u, .negative = 1u, .kind = CLI_SLICE_CLOSE}
  };
  cli_slice_close(v, 5u, cli_wall_now() + 2.0);
  check(v[5].a == 3u && v[5].b == 2u && !v[1].users && !v[4].users,
        name, "resolving an earlier goal must not restore a proof dropped by a later goal");
  v[1].users = 2u;
  v[4] = (CliSliceStep){.a = 1u, .b = 1u, .kind = CLI_SLICE_OTHER};
  check(cli_slice_gain(v, v + 4, 2u, 0u) > 0 && !cli_slice_gain(v, v + 4, 2u, 3u),
        name, "count a self-overlap once and avoid introducing a new rewrite");
  v[1].users++;
  check(!cli_slice_gain(v, v + 4, 2u, 0u), name, "another citation keeps the self-overlap alive");
  // Row six sees both citations to row three. Replacing the fifth
  // row releases the fourth and makes the sixth worth trying again.
  CliSlice *g = calloc(1u, sizeof *g);
  if (g) {
    g->n = 6u;
    g->step[1] = (CliSliceStep){.l = fx, .r = x, .users = 3u};
    g->step[2] = (CliSliceStep){.l = fa, .r = fb, .users = 1u};
    g->step[3] = (CliSliceStep){.l = a, .r = fb, .a = 1u, .b = 2u, .users = 2u, .kind = CLI_SLICE_OTHER};
    g->step[4] = (CliSliceStep){.l = fb, .r = a, .a = 3u, .users = 1u, .kind = CLI_SLICE_OTHER};
    g->step[5] = (CliSliceStep){.l = b, .r = a, .a = 4u, .b = 1u, .users = 1u, .kind = CLI_SLICE_RW};
    g->step[6] = (CliSliceStep){.l = a, .r = b, .a = 3u, .b = 1u, .users = 1u, .kind = CLI_SLICE_RW};
    for (u32 i = 1u; i <= g->n; i++) {
      cli_slice_measure(g->step + i);
    }
    cli_slice_reduce(g, cli_wall_now() + 2.0);
  }
  check(g && g->step[4].removed && g->step[5].a == 2u && g->step[5].b == 1u,
        name, "the first visit releases a shared intermediate");
  check(g && g->step[3].removed && g->step[6].a == 2u && g->step[6].b == 1u &&
            g->step[2].users == 2u && g->step[1].users == 2u && mark == HEAP_NEXT,
        name, "revisit a citation made unique by an earlier change");
  free(g);
  check(completion_slice_filter(a, b, fa, fb, fx, x), name,
        "size filtering agrees with the native matcher in both orientations");
  CliSliceStep high = {.l = fa, .r = term_new_fvr(WMO_VAR_CNT_CAP)};
  cli_slice_measure(&high);
  lo_slice_sizes(&high);
  check(!high.ground && !high.no_shrink && !high.no_grow, name,
        "an uncounted variable leaves both size directions open");
  FILE *outstanding = cli_slice_begin(NULL);
  if (outstanding) {
    fputs("interrupted\n", outstanding);
  }
  completion_proof_reset(NULL);
  check(!g_cli_slice, name, "discard an interrupted capture before the next proof");
}

// Records 1 and 2 are the input rules. Some citations come from outside v.
static void test_order_neutral(void) {
  const char *name = "order proof neutral edits";
  Term a = term_new_ctr(PC_LAB_BASE + 1u, NULL, 0u);
  Term b = term_new_ctr(PC_LAB_BASE + 2u, NULL, 0u);
  Term x = term_new_fvr(0u);
  Term fa = term_new_ctr(PC_LAB_BASE + 3u, &a, 1u);
  Term fx = term_new_ctr(PC_LAB_BASE + 3u, &x, 1u);
  for (u32 inputs = 0u; inputs <= 2u; inputs += 2u) {
    CliSliceStep v[] = {
      {0},
      {.l = fx, .r = b, .users = 1u},
      {.l = a, .r = b, .users = 2u},
      {.l = fa, .r = a, .a = 1u, .b = 2u, .users = 2u, .kind = CLI_SLICE_RW},
      {.l = fa, .r = b, .a = 3u, .b = 2u, .users = 1u, .kind = CLI_SLICE_RW}
    };
    for (u32 i = 1u; i <= 4u; i++) {
      cli_slice_measure(v + i);
    }
    cli_slice_reduce_steps(v, 4u, cli_wall_now() + 2.0, inputs, cli_emit_late);
    if (inputs) {
      check(v[4].a == 1u && !v[4].b && v[4].kind == CLI_SLICE_OTHER && !v[3].removed, name,
            "cite one parent in place of two even when no record drops out");
    } else {
      check(v[4].a == 3u && v[4].b == 2u, name, "leave completion proofs unchanged");
    }
  }
  CliSliceStep v[] = {
    {0},
    {.l = fx, .r = x, .users = 1u},
    {.l = a, .r = b, .users = 2u},
    {.l = fx, .r = b, .a = 1u, .users = 1u, .kind = CLI_SLICE_OTHER},
    {.l = fa, .r = a, .a = 3u, .b = 2u, .users = 2u, .kind = CLI_SLICE_RW},
    {.l = fa, .r = b, .a = 4u, .b = 2u, .users = 1u, .kind = CLI_SLICE_RW}
  };
  for (u32 i = 1u; i <= 5u; i++) {
    cli_slice_measure(v + i);
  }
  cli_slice_reduce_steps(v, 5u, cli_wall_now() + 2.0, 2u, cli_emit_late);
  check(v[3].removed && v[4].a == 1u && !v[4].b && v[5].a == 4u && v[5].b == 2u, name,
        "a neutral edit must not keep a record that an earlier row can drop");
}

static void test_forward_shortcuts(void) {
  const char *name = "short forward demodulation";
  PcParse scope;
  const char *text[] = {
    "X = g(X)", "f(X,Y) = q(X,Y)", "f(g(a),g(b)) = c", "f(a,g(b)) = c",
    "f(a,b) = c", "q(a,b) = c", "f(g(X),X) = b", "f(a,c) = b", "f(a,a) = b",
    "q(g(a),g(b)) = c", "f(g(g(a)),b) = c",
    "k(g(a),g(b)) = c", "k(X,Y) = f(X,Y)",
    "k(a,b) = c", "k(X,Y) = f(g(X),g(Y))"
  };
  enum { N = sizeof text / sizeof *text };
  FolLit lit[N];
  FolClause row[N], *clauses[N];
  for (int i = 0; i < N; i++) {
    lit[i] = (FolLit){pc_parse_read(text[i], &scope), 0};
    row[i] = (FolClause){lit + i, 1u};
    clauses[i] = row + i;
  }
  u32 guard[N] = {0}, assume[N] = {0}, rule[] = {0u, 0u, 1u};
  FolClause *mid[] = {clauses[3], clauses[4]};
  CnfFdRec fd = {.pre = clauses[2], .n = 3u, .cap = 3u, .rule = rule, .mid = mid};
  CnfState *s = calloc(1u, sizeof *s);
  check(s != NULL, name, "prepare a clausal trace");
  if (!s) {
    return;
  }
  s->n = N;
  s->clauses = clauses;
  s->cguard = guard;
  s->cassume = assume;
  FofFdPath path;
  double end = cli_wall_now() + 2.0;
  u64 mark = HEAP_NEXT;
  const CnfFdRec *cut = fof_short_fd(s, 5u, &fd, &path, end);
  check(cut != &fd && cut->pre == fd.pre && cut->n == 2u &&
            cut->rule[0] == 0u && cut->rule[1] == 1u && cut->mid[0] == clauses[4],
        name, "use one reversed rule at two sites before the final rewrite");
  check(fd.n == 3u && fd.mid[0] == clauses[3] && fd.rule[1] == 0u && HEAP_NEXT == mark,
        name, "leave the original trace and term heap unchanged");
  check(fof_short_fd(s, 5u, &fd, &path, 0.0) == &fd, name, "keep every step after expiry");
  guard[0] = 1u;
  check(fof_short_fd(s, 5u, &fd, &path, end) == &fd, name, "ignore a guarded rule");
  guard[0] = 0u;
  assume[5] = 1u;
  check(fof_short_fd(s, 5u, &fd, &path, end) == &fd, name, "skip a conditional proof");
  assume[5] = 0u;
  lit[0].sign = 1u;
  check(fof_short_fd(s, 5u, &fd, &path, end) == &fd, name, "never rewrite by a disequality");
  lit[0].sign = 0u;
  check(!fof_fd_step(clauses[0], clauses[6], clauses[7]) &&
            fof_fd_step(clauses[0], clauses[6], clauses[8]),
        name, "share the substitution of X with the unchanged argument");
  lit[8].sign = 1u;
  check(!fof_fd_step(clauses[0], clauses[6], clauses[8]), name, "preserve the sign");
  check(!fof_fd_step(clauses[0], clauses[10], clauses[4]),
        name, "nested occurrences require successive applications");
  CnfFdRec *records[N] = {[5] = &fd};
  FolTrace trace[N] = {[5] = {FOL_INF_DEMOD, 11u, 12u}};
  s->trace = trace;
  s->fdrec = records;
  s->fdrec_cap = N;
  for (int pass = 0; pass <= 1; pass++) {
    char *proof = NULL;
    size_t size = 0u;
    FILE *out = open_memstream(&proof, &size);
    u8 done[N] = {[0] = 1u, [1] = 1u, [11] = 1u, [12] = 1u};
    int ok = out && prepass_emit_c(out, s, 5u, done, NULL, 0, NULL, 0u, pass ? end : 0.0);
    if (out) {
      fclose(out);
    }
    check(ok && proof && strstr(proof, "cnf(p5_f0,") && strstr(proof, "cnf(p5,") &&
              strstr(proof, "[p5_f0, p0]") &&
              ((strstr(proof, "p5_f2") == NULL) == pass) &&
              strstr(proof, pass ? "[p5_f1, p1]" : "[p5_f2, p1]"),
          name, "renumber the surviving links and retain the original result name");
    free(proof);
  }
  trace[5] = (FolTrace){FOL_INF_PARAMOD, 1u, 9u};
  for (int pass = 0; pass <= 3; pass++) {
    char *proof = NULL;
    size_t size = 0u;
    FILE *out = open_memstream(&proof, &size);
    u8 done[N] = {[0] = 1u, [9] = 1u};
    guard[9] = pass == 2;
    assume[1] = pass == 3;
    int ok = out && prepass_emit_c(out, s, 5u, done, NULL, 0, NULL, 0u, pass ? end : 0.0);
    if (out) {
      fclose(out);
    }
    if (pass == 1) {
      check(ok && proof && !done[1] && !strstr(proof, "p5_f") &&
                strstr(proof, "inference(demodulation, [status(thm)], [p9, p0])"),
            name, "combine a superposition and its simplifications before visiting unused parents");
    } else {
      check(ok && proof && done[1] && strstr(proof, "cnf(p5_f0,") &&
                strstr(proof, "inference(superposition, [status(thm)], [p1, p9])"),
            name, "preserve a guarded, conditional or untimed initial inference");
    }
    free(proof);
  }
  check(trace[5].rule == FOL_INF_PARAMOD && trace[5].parent_a == 1u && fd.n == 3u,
        name, "leave the original parent and rule unchanged");
  assume[1] = 0u;
  u32 tail_rule[] = {0u, 1u};
  FolClause *tail_mid[] = {clauses[4]};
  CnfFdRec tail = {.pre = clauses[3], .n = 2u, .cap = 2u, .rule = tail_rule, .mid = tail_mid};
  trace[5] = (FolTrace){FOL_INF_PARAMOD, 2u, 0u};
  records[5] = &tail;
  cut = fof_short_fd(s, 5u, &tail, &path, end);
  check(cut && cut != &tail && cut->pre == clauses[4] && cut->n == 1u && cut->rule[0] == 1u &&
            path.direct.rule == FOL_INF_DEMOD && path.direct.parent_a == 2u && path.direct.parent_b == 0u,
        name, "fold the generating inference into a prefix when the final rule differs");
  char *proof = NULL;
  size_t size = 0u;
  FILE *out = open_memstream(&proof, &size);
  u8 done[N] = {[0] = 1u, [1] = 1u, [2] = 1u};
  int ok = out && prepass_emit_c(out, s, 5u, done, NULL, 0, NULL, 0u, end);
  if (out) {
    fclose(out);
  }
  check(ok && proof && !strstr(proof, "p5_f1") &&
            strstr(proof, "inference(demodulation, [status(thm)], [p2, p0])") &&
            strstr(proof, "inference(demodulation, [status(thm)], [p5_f0, p1])") &&
            trace[5].rule == FOL_INF_PARAMOD && tail.pre == clauses[3] && tail.n == 2u,
        name, "emit a direct prefix and the remaining suffix without altering the trace");
  free(proof);
  u32 loop_rule[] = {12u, 12u, 0u, 0u, 1u};
  FolClause *loop_mid[] = {clauses[11], clauses[2], clauses[3], clauses[4]};
  CnfFdRec loop = {.pre = clauses[2], .n = 5u, .cap = 5u, .rule = loop_rule, .mid = loop_mid};
  trace[5] = (FolTrace){FOL_INF_PARAMOD, 13u, 14u};
  records[5] = &loop;
  cut = fof_short_fd(s, 5u, &loop, &path, end);
  check(fof_fd_step(clauses[12], clauses[13], clauses[4]) &&
            cut && cut->pre == clauses[2] && cut->n == 2u &&
            cut->rule[0] == 0u && cut->rule[1] == 1u && cut->mid[0] == clauses[4],
        name, "a direct prefix must not revive the discarded rule of a loop");
  free(s);
}

static void test_order_shortcuts(void) {
  const char *name = "order proof shortcuts";
  LoState *s = calloc(1u, sizeof *s);
  LoTrace *t = calloc(1u, sizeof *t);
  check(s != NULL && t != NULL, name, "prepare a lattice certificate");
  if (s == NULL || t == NULL) {
    free(s);
    free(t);
    return;
  }
  s->trace = t;
  s->end = cli_wall_now() + 2.0;
  u16 a = lo_term(s, 2u, 0u, 0u), b = lo_term(s, 3u, 0u, 0u);
  u16 c = lo_term(s, 4u, 0u, 0u), d = lo_term(s, 5u, 0u, 0u);
  u16 e = lo_term(s, 6u, 0u, 0u);
  u16 fa = lo_term(s, LO_UNARY + 7u, a, 0u), fb = lo_term(s, LO_UNARY + 7u, b, 0u);
  u16 fe = lo_term(s, LO_UNARY + 7u, e, 0u), fc = lo_term(s, LO_UNARY + 7u, c, 0u);
  int ac = lo_rw(s, -1, -2, a, c);
  int ca = lo_rw(s, -2, -1, c, a);
  check(ca != ac, name, "do not replace a short certificate by an unused reversed proof");
  int first = lo_rw(s, -3, ac, fa, d);
  int detour = lo_rw(s, first, -4, fb, d);
  int next = lo_rw(s, detour, -5, fe, d);
  int last = lo_rw(s, next, -6, fc, d);
  int goal = lo_step(s, d, d, -7, last, 1);
  lo_mark(t, goal);
  lo_shorten(s, goal, cli_wall_now() - 1.0);
  check(t->row[last].p == next && t->live[detour], name, "keep the trace when out of time");
  lo_shorten(s, goal, s->end);
  check(t->row[last].p == first && t->row[last].q == ac &&
            !t->live[detour] && !t->live[next] && t->live[ac] && t->live[first] && t->live[last],
        name, "use a single rewrite under f and remove both unused links");
  check(t->row[goal].negative && t->row[goal].p == -7 && t->row[goal].q == last,
        name, "leave the original negative premise and closing step intact");
  int reflex = lo_step(s, fa, fa, -8, 0, 0);
  int lifted = lo_rw(s, reflex, ac, fa, fc);
  int close = lo_step(s, fc, fc, -9, lifted, 1);
  lo_mark(t, close);
  lo_shorten(s, close, s->end);
  check(t->row[close].q == ac && !t->live[lifted] && !t->live[reflex],
        name, "apply a rule inside the goal instead of lifting it through a reflexive context");
  free(t);
  free(s);
}

static void test_order_instance(void) {
  const char *name = "order proof host instantiation";
  LoState *s = calloc(1u, sizeof *s);
  LoTrace *t = calloc(1u, sizeof *t);
  check(s && t, name, "prepare a lattice certificate");
  if (!s || !t) {
    free(s);
    free(t);
    return;
  }
  PcParse scope;
  FolLit lit[] = {{pc_parse_read("f(g(X),X) = X", &scope), 0},
                  {pc_parse_read("g(X) = X", &scope), 0}};
  FolClause c[] = {{lit, 1u}, {lit + 1, 1u}};
  FolClause *input[] = {c, c + 1};
  s->trace = t;
  s->end = cli_wall_now() + 2.0;
  s->op[0] = term_ext(term_ctr_at(lit[0].atom, 0u));
  u32 g = term_ext(term_ctr_at(lit[1].atom, 0u));
  u16 a = lo_term(s, 2u + term_ext(pc_parse_read("a", &scope)), 0u, 0u);
  u16 b = lo_term(s, 2u + term_ext(pc_parse_read("b", &scope)), 0u, 0u);
  u16 ga = lo_term(s, LO_UNARY + g, a, 0u);
  int host = lo_step(s, lo_term(s, 0u, ga, a), a, -1, 0, 0);
  int step = lo_rw(s, host, -2, lo_term(s, 0u, a, a), a);
  int goal = lo_step(s, a, a, -3, step, 1);
  lo_mark(t, goal);
  u64 mark = HEAP_NEXT;
  lo_fold_hosts(s, goal, input, 2, 0.0);
  check(t->row[step].p == host && t->live[host], name, "skip after expiry");
  lit[1].sign = 1u;
  lo_fold_hosts(s, goal, input, 2, s->end);
  check(t->row[step].p == host, name, "reject a negative rule");
  lit[1].sign = 0u;
  t->row[step].b = lo_save(s, b);
  lo_fold_hosts(s, goal, input, 2, s->end);
  check(t->row[step].p == host, name, "share the binding on both sides");
  t->row[step].b = lo_save(s, a);
  lo_fold_hosts(s, goal, input, 2, s->end);
  check(t->row[step].p == -1 && t->row[step].q == -2 && !t->live[host] &&
            t->live[step] && t->live[goal] && HEAP_NEXT == mark,
        name, "rewrite the general host directly and restore the term heap");
  FolLit extra[] = {{pc_parse_read("f(g(a),a) = b", &scope), 0},
                    {pc_parse_read("f(X,Y) = Y", &scope), 0}};
  FolClause pair[] = {{extra, 1u}, {extra + 1, 1u}};
  FolClause *premises[] = {pair, c + 1, pair + 1};
  int first = lo_rw(s, -1, -2, lo_term(s, 0u, a, a), b);
  int last = lo_rw(s, first, -3, a, b);
  int end = lo_step(s, a, a, -4, last, 1);
  lo_mark(t, end);
  mark = HEAP_NEXT;
  lo_fold_hosts(s, end, premises, 3, 0.0);
  check(t->live[first] && t->row[last].p == first, name, "keep a rewrite when out of time");
  lo_fold_hosts(s, end, premises, 3, s->end);
  check(t->row[last].p == -1 && t->row[last].q == -3 && !t->live[first] &&
            t->live[last] && t->live[end] && HEAP_NEXT == mark,
        name, "skip a rewrite inside an argument the next rule discards");
  FolLit specific = {pc_parse_read("f(g(X),Y) = X", &scope), 0};
  FolClause source = {&specific, 1u};
  FolClause *swapped[] = {pair + 1, &source};
  u16 gb = lo_term(s, LO_UNARY + g, b, 0u);
  int instance = lo_step(s, lo_term(s, 0u, gb, a), a, -1, 0, 0);
  int target = lo_rw(s, instance, -2, b, a);
  int close = lo_step(s, b, b, -3, target, 1);
  lo_mark(t, close);
  mark = HEAP_NEXT;
  lo_fold_hosts(s, close, swapped, 2, s->end);
  check(t->row[target].p == -2 && t->row[target].q == -1 &&
            !t->live[instance] && t->live[target] && t->live[close] && HEAP_NEXT == mark,
        name, "rewrite the other parent when a specific pattern cannot match the general host");
  FolLit ground = {pc_parse_read("g(a) = b", &scope), 0};
  FolClause site = {&ground, 1u};
  FolClause *overlap[] = {c, &site};
  int under = lo_rw(s, host, -2, lo_term(s, 0u, b, a), a);
  int done = lo_step(s, a, a, -3, under, 1);
  lo_mark(t, done);
  mark = HEAP_NEXT;
  lo_fold_hosts(s, done, overlap, 2, s->end);
  check(t->row[under].p == -1 && t->row[under].q == -2 && !t->live[host] &&
            t->live[under] && t->live[done] && HEAP_NEXT == mark,
        name, "use the known instance to overlap a ground rule at a nonvariable site");
  t->row[under].p = host;
  t->row[under].b = lo_save(s, b);
  lo_mark(t, done);
  lo_fold_hosts(s, done, overlap, 2, s->end);
  check(t->row[under].p == host && t->live[host],
        name, "an overlap cannot change the other side of the instance");
  t->row[under].b = lo_save(s, a);
  overlap[0] = pair + 1;
  lo_mark(t, done);
  lo_fold_hosts(s, done, overlap, 2, s->end);
  check(t->row[under].p == host && t->live[host],
        name, "retain a specialization when the rewrite is below a source variable");
  free(t);
  free(s);
  pc_sym_reset();
}

static void test_order_ancestors(void) {
  const char *name = "order proof ancestor reuse";
  LoState *s = calloc(1u, sizeof *s);
  LoTrace *t = calloc(1u, sizeof *t);
  check(s && t, name, "prepare a lattice certificate");
  if (!s || !t) {
    free(s);
    free(t);
    return;
  }
  PcParse scope;
  FolLit lit[] = {{pc_parse_read("f(a) = f(b)", &scope), 0},
                  {pc_parse_read("f(X) = X", &scope), 0},
                  {pc_parse_read("f(b) = b", &scope), 0},
                  {pc_parse_read("a = b", &scope), 1}};
  FolClause c[] = {{lit, 1u}, {lit + 1, 1u}, {lit + 2, 1u}, {lit + 3, 1u}};
  FolClause *input[] = {c, c + 1, c + 2, c + 3};
  s->trace = t;
  s->end = cli_wall_now() + 2.0;
  u16 a = lo_term(s, 2u + term_ext(pc_parse_read("a", &scope)), 0u, 0u);
  u16 b = lo_term(s, 2u + term_ext(pc_parse_read("b", &scope)), 0u, 0u);
  u16 fb = lo_term(s, LO_UNARY + term_ext(term_ctr_at(lit[0].atom, 0u)), b, 0u);
  int first = lo_rw(s, -1, -2, a, fb);
  int last = lo_rw(s, first, -3, a, b);
  int goal = lo_step(s, a, a, -4, last, 1);
  lo_mark(t, goal);
  u64 mark = HEAP_NEXT;
  lo_fold_hosts(s, goal, input, 4, 0.0);
  check(t->row[last].p == first && t->live[first], name, "skip after expiry");
  lit[1].sign = 1u;
  lo_fold_hosts(s, goal, input, 4, s->end);
  check(t->row[last].p == first && t->live[first], name, "exclude a negative ancestor");
  lit[1].sign = 0u;
  lo_fold_hosts(s, goal, input, 4, s->end);
  check(t->row[last].p == -1 && t->row[last].q == -2 && !t->live[first] && t->live[last],
        name, "apply the earlier general rule on both sides and drop the intermediate rewrite");
  check(t->row[goal].negative && t->row[goal].p == -4 && t->row[goal].q == last &&
            t->live[goal] && HEAP_NEXT == mark,
        name, "keep the closing row and release the temporary terms");
  lit[0].atom = pc_parse_read("f(f(f(a))) = a", &scope);
  lit[3].atom = pc_parse_read("f(a) = a", &scope);
  u32 op = LO_UNARY + term_ext(term_ctr_at(lit[0].atom, 0u));
  u16 fa = lo_term(s, op, a, 0u);
  int nested = lo_rw(s, -1, -2, lo_term(s, op, fa, 0u), a);
  int derived = lo_rw(s, nested, -2, fa, a);
  int close = lo_step(s, a, a, -4, derived, 1);
  lo_mark(t, close);
  lo_fold_hosts(s, close, input, 4, s->end);
  check(t->row[close].q == -2 && !t->live[nested] && !t->live[derived], name,
        "cite the general rule when the shortened rule becomes an instance");
  free(t);
  free(s);
  pc_sym_reset();
}

static void test_completion_fold_choice(void) {
  const char *name = "completion proof fold choice";
  const char *text = "SIGNATURE     a: -> ANY\n"
                     "              f: ANY ANY -> ANY\n"
                     "              sF0: ANY -> ANY\n"
                     "              sF1: -> ANY\n"
                     "ORDERING      KBO\n"
                     "              f > a > sF0 > sF1\n"
                     "VARIABLES     X: ANY\n"
                     "EQUATIONS     sF0(X) = f(X,X)\n"
                     "              sF1 = f(a,a)\n"
                     "CONCLUSION    sF1 = a\n";
  PrProblem pr;
  pr_load_header("input", text, &pr);
  pr_load_terms(&pr, text);
  pr.fresh_sym_base = pr_sym_find(&pr, "sF0", 3u) - PR_LABEL_BASE;
  pr.n_fresh_syms = 2u;
  KboConfig ordering = {pr.weights, pr.precedence, pr.n_syms + PR_LABEL_BASE, 1u};
  AtpState *state = thvm_atp_init(&ordering, 100u);
  FILE *out = tmpfile();
  check(state != NULL && out != NULL, name, "create a completion trace");
  if (state != NULL && out != NULL) {
    for (u32 i = 0u; i < 2u; i++) {
      pr.sym_def_trace[pr.fresh_sym_base + i] = state->n_trace;
      thvm_atp_add_equation(state, pr.eq_l[i], pr.eq_r[i]);
    }
    Term l = 0, r = 0;
    CliFoldStep steps[CLI_FOLD_MAX];
    u8 printed[8] = {0};
    u32 n = 0u;
    check(cli_fold_chain(out, state, &pr, pr.goal_l, pr.goal_r, 0,
                         &l, &r, steps, &n, printed) &&
          n == 1u && steps[0].def == pr.sym_def_trace[pr.fresh_sym_base + 1u] &&
          kbo_eq(l, pr.eq_r[1]) && kbo_eq(r, pr.goal_r),
          name, "an overlapping body cannot take the folded symbol's place");
  }
  if (out != NULL) {
    fclose(out);
  }
  if (state != NULL) {
    thvm_atp_free(state);
  }
}

// FindProof --check --szs on a proof text, in a forked child; the
// verdict line lands in out.
static void run_check(const char *proof, char *out, size_t cap) {
  out[0] = '\0';
  char tmp[] = "/tmp/thvm_proof_leaves_XXXXXX";
  int tfd = mkstemp(tmp);
  if (tfd < 0) {
    return;
  }
  size_t len = strlen(proof);
  if (write(tfd, proof, len) != (ssize_t)len) {
    close(tfd);
    unlink(tmp);
    return;
  }
  close(tfd);
  int fd[2];
  if (pipe(fd) != 0) {
    unlink(tmp);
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
    int rc = proof_check_main(tmp, 1);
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
    if (keep > cap - 1 - n) {
      keep = cap - 1 - n;
    }
    memcpy(out + n, sink, keep);
    n += keep;
  }
  out[n] = '\0';
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
  unlink(tmp);
}

// Encompassment demodulation rewrites with an unorientable equation
// wherever the skolem-ground order decreases, and that order compares
// variables by id.  The emitter's replay of a treatment must run on the
// numbering the engine normalized under (the queue's renumbered pair), or a
// commutativity step picks the other instance, the record does not follow
// from its parent, and the proof is withheld (LAT147-1 under the encompass
// lane: solved in a second, no proof).
static void test_encompass_proof(void) {
  const char *name = "LAT147-1.p --encompass-demod";
  char path[1024];
  data_path("ueq/LAT147-1.p", path, sizeof path);
  static const char *const flags[] = {"--encompass-demod", "--max-steps=5000000", "--fof-sat=0"};
  run_proof(path, 20, flags, 3, NULL);
  char what[66000];
  snprintf(what, sizeof what, "want Unsatisfiable with a proof:\n%.2000s", g_out);
  check(strstr(g_out, "SZS status Unsatisfiable") != NULL &&
            strstr(g_out, "SZS output end") != NULL,
        name, what);
  char verdict[4096];
  run_check(g_out, verdict, sizeof verdict);
  snprintf(what, sizeof what, "want the proof VerifiedGood:\n%s", verdict);
  check(strstr(verdict, "SZS status VerifiedGood") != NULL, name, what);
}

static void test_tff_checker_parser(void) {
  const char *name = "typed checker parser";
  char source[PC_NAME] = "";
  pc_tff_begin();
  check(pc_tff_read("tff(pred,type,(p: ($int * $rat) > $o))", &pc_tff_inputs, NULL) ==
        PC_TFF_DECLARATION, name, "read a type declaration");
  check(pc_tff_read("tff('seed 1',axiom,![X:$int]:p(X,-1/2),file('original.p',seed))",
                    &pc_tff_steps, source) == PC_TFF_FORMULA && strcmp(source, "original.p") == 0,
        name, "read a typed quantifier, signed numeral and file citation");
  check(pc_tff_read("tff(bad,axiom,![X:]:p(X))", &pc_tff_steps, NULL) == PC_TFF_UNREAD,
        name, "reject an invalid binder type");
  check(pc_tff_read("tff(bad,type,(p: $int >))", &pc_tff_steps, NULL) == PC_TFF_UNREAD,
        name, "reject an incomplete type declaration");
  check(pc_tff_read("tff(bad,plain,$false,inference(unknown_rule,[,],[]))", &pc_tff_steps, NULL) ==
        PC_TFF_UNREAD, name, "reject a malformed source annotation");
  pc_tff_end();

  char verdict[1024];
  run_check("tff(typed,plain,$true,inference(unchecked_rule,[status(thm)],[])).\n"
            "fof(a,axiom,p).\n"
            "fof(b,axiom,~p).\n"
            "cnf(c,plain,$false,inference(resolution,[status(thm)],[a,b])).\n",
            verdict, sizeof verdict);
  check(strstr(verdict, "SZS status Unknown") != NULL, name,
        "an otherwise replayable untyped refutation cannot confirm a typed record");
}

static void test_detachment_demands(void) {
  const char *name = "backward condensed detachment";
  thvm_init();
  pc_sym_reset();
  PcParse scope;
  const char *facts[] = {"seed(a,k)", "seed(V,k)", "seed(b,k)", "seed(a,a)"};
  for (int pass = 0; pass < 4; pass++) {
    DetState *state = calloc(1u, sizeof *state);
    DpSearch *search = calloc(1u, sizeof *search);
    DcSearch *pool = calloc(1u, sizeof *pool);
    if (!state || !search || !pool) {
      check(0, name, "allocation");
      free(pool);
      free(search);
      free(state);
      return;
    }
    state->limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
    state->end = cli_wall_now() + 2.0;
    state->horn = 1;
    search->s = state;
    search->d = pool;
    search->goal = pc_parse_formula("out(a)", &scope);
    Term a = pc_parse_formula("link(mid(X),out(X))", &scope);
    Term b = pc_parse_formula("link(seed(X,Y),mid(X))", &scope);
    Term f = pc_parse_formula(facts[pass], &scope);
    search->arrow = term_ext(a);
    dc_queue(pool, a, 0u, 0u, 1u, 1u);
    dc_queue(pool, b, 0u, 1u, 1u, 1u);
    dc_queue(pool, f, 0u, 2u, 1u, 1u);
    dp_backward(search);
    if (pass == 2) {
      check(!pool->hit && pool->n == 3u && !state->stop, name,
            "a different first argument cannot supply the premise");
    } else {
      RewriteSubst sub = {{0}};
      check(pool->hit == 5 && pool->target[4].parent == 2 && pool->target[4].rule == 3 &&
            pool->target[5].parent == 1 && pool->target[5].rule == 4 &&
            thvm_match(pool->target[5].term, search->goal, &sub), name,
            "reconstruct both applications from the unexpanded theorem pool");
    }
    if (!pass) {
      pool->hit = 0u;
      search->bound = 2u;
      search->general = embedded_calloc(1u, sizeof *search->general);
      search->need = embedded_calloc(1u, sizeof *search->need);
      search->general->entry = search->need->entry = CT_NONE;
      Term large = pc_parse_formula("big(a,k)", &scope);
      Term seed  = pc_parse_formula("fact(a,k)", &scope);
      search->goal = pc_parse_formula("want(a,k)", &scope);
      check(dp_offer(search, seed, 0u, 1u), name, "keep oversized original formulas");
      check(!dp_offer(search, large, 1u, 2u) && search->cut && pool->n == 6u,
            name, "a deferred formula has no index entry");
      check(dp_offer(search, search->goal, 1u, 2u) && pool->hit == 7u, name,
            "a direct answer bypasses the formula bound");
      pool->hit = 0u;
      search->bound = 3u;
      check(dp_offer(search, large, 1u, 2u) && pool->n == 8u, name,
            "the larger search can use previously deferred formulas");
      fol_ct_free(search->general);
      fol_ct_free(search->need);
    }
    free(pool);
    free(search);
    free(state);
  }
}

static void test_ground_index(void) {
  thvm_init();
  const char *name = "ground propositional replay";
  Term constants[256], blocks[161], group[256];
  for (int j = 0; j < 256; j++) {
    constants[j] = term_new_ctr(PC_LAB_BASE + (u32)j, NULL, 0u);
  }
  u32 pred = PC_LAB_BASE + 256u;
  for (int i = 0; i < 160; i++) {
    for (int j = 0; j < 256; j++) {
      group[j] = term_new_ctr(pred, (Term[]){constants[i], constants[j]}, 2u);
    }
    for (int n = 256; n > 1; n /= 2) {
      for (int j = 0; j < n / 2; j++) {
        group[j] = fol_mk_and(group[2 * j], group[2 * j + 1]);
      }
    }
    blocks[i] = group[0];
  }
  Term hit  = term_new_ctr(pred, (Term[]){constants[159], constants[255]}, 2u);
  Term miss = term_new_ctr(pred, (Term[]){constants[255], constants[159]}, 2u);
  blocks[160] = fol_mk_not(hit);
  check(pc_prop_entails(blocks, 161, 0) == PC_VALID, name, "conflict on the last of 40960 distinct atoms");
  blocks[160] = fol_mk_not(miss);
  check(pc_prop_entails(blocks, 161, 0) == PC_UNKNOWN, name, "swapping arguments of a predicate loses the conflict");

  PcProp *p = calloc(1u, sizeof *p);
  check(p != NULL, name, "workspace allocated");
  if (p) {
    Term eq = term_new_ctr(PC_LAB_EQ, (Term[]){constants[1], constants[2]}, 2u);
    Term rev = term_new_ctr(PC_LAB_EQ, (Term[]){constants[2], constants[1]}, 2u);
    int v = pc_prop_atom(p, eq, pc_prop_hash(eq));
    int a = pc_prop_atom(p, hit, 17u);
    int b = pc_prop_atom(p, miss, 17u);
    int fresh = pc_prop_fresh(p);
    int ok = 1;
    for (int j = 0; j < 2048; j++) {
      ok &= pc_prop_var(p, PC_LAB_BASE + (u32)j) == j + 4;
    }
    for (int j = 2047; j >= 0; j--) {
      ok &= pc_prop_var(p, PC_LAB_BASE + (u32)j) == j + 4;
    }
    check(ok && fresh == 4 && p->nv == 2052, name, "distinct propositional and fresh names");
    check(v == pc_prop_atom(p, rev, pc_prop_hash(rev)), name, "both equation orientations share a variable");
    check(a != b && pc_prop_atom(p, hit, 17u) == a && pc_prop_atom(p, miss, 17u) == b,
          name, "equal hashes still require structural identity");
    free(p);
  }
}

static void test_wide_predicates(void) {
  thvm_init();
  pc_sym_reset();
  int saved = pc_curry_on;
  pc_curry_on = 1;
  PcParse scope;
  const char *name = "wide predicates";
#define MID15 ",c,c,c,c,c,c,c,c,c,c,c,c,c,c,c,"
#define FUN17 "f(a" MID15 "b)"
  Term fn17 = pc_parse_term_ctx(FUN17, NULL, 0, NULL, 0);
  check(fn17 && pc_ap2_lab != PC_NOT_FOUND && term_ext(fn17) == pc_ap2_lab,
        name, "witness terms stay curried");
  Term eq = pc_parse_read(FUN17 " = " FUN17, &scope);
  Term ne = pc_parse_read(FUN17 " != " FUN17, &scope);
  check(eq && term_ext(eq) == PC_LAB_EQ && term_eq_struct(term_ctr_at(eq, 0), fn17) &&
        term_eq_struct(term_ctr_at(eq, 1), fn17), name, "both equality operands stay curried");
  check(ne && term_ext(ne) == PC_LAB_NOT && term_eq_struct(term_ctr_at(ne, 0), eq),
        name, "both disequality operands stay curried");
  Term w = pc_parse_read("w(" FUN17 MID15 FUN17 ")", &scope);
  check(w && term_ext(w) == pc_lookup("w") && term_ctr_n(w) == 17 &&
        term_eq_struct(term_ctr_at(w, 0), fn17) && term_eq_struct(term_ctr_at(w, 16), fn17),
        name, "native predicate with curried arguments");
  check(!pc_parse_read("'ap2:'(a,b)", &scope) && !pc_parse_read("'wide:f/17'", &scope),
        name, "reserved symbols cannot be supplied by a proof");
  Term left  = pc_parse_read("w(X" MID15 "b)", &scope);
  Term right = pc_parse_read("~w(a" MID15 "X)", &scope);
  Term same  = pc_parse_read("w(a" MID15 "X)", &scope);
  Term extra = pc_parse_read("~w(a" MID15 "X,b)", &scope);
  check(pc_clause_sup(left, right, 0) == PC_VALID, name, "unit variables are renamed apart");
  check(pc_clause_sup(left, same, 0) == PC_UNKNOWN, name, "same sign cannot cancel");
  check(pc_clause_sup(left, extra, 0) == PC_UNKNOWN, name, "every argument is required");
  Term rule  = pc_parse_read("~q(X) | w(X" MID15 "X)", &scope);
  Term fact  = pc_parse_read("q(a)", &scope);
  Term valid = pc_parse_read("w(a" MID15 "a)", &scope);
  Term wrong = pc_parse_read("w(a" MID15 "b)", &scope);
  check(pc_clause_sup(fact, rule, valid) == PC_VALID, name, "substitute in the entire resolvent");
  check(pc_clause_sup(fact, rule, wrong) == PC_UNKNOWN, name, "reject a changed last argument");
#undef FUN17
#undef MID15
  pc_curry_on = saved;
  pc_sym_reset();
}

int main(void) {
  test_tff_checker_parser();
  test_encompass_proof();
  test_horn_release_leaf();
  test_slice_rebuild();
  test_truth_constant_literal();
  test_symbol_bound_brackets();
  test_sine_text_select();
  test_sine_text_problem();
  test_sine_text_no_seed();
  test_unused_definition();
  test_sine_included_no_include();
  test_erd_input();
  test_original_unit();
  test_sine_goal_guessing();
  test_equality_proxy();
  test_updr_saturation();
  test_definition_halves();
  test_vampire_naming();
  test_general_splitting();
  test_newcnf_naming();
  test_tgt_nested_definitions();
  test_vpp_step_proofs();
  test_lane_goal_guessing();
  test_tight_skolem_proof();
  test_definitional_cnf_proof();
  test_iff_naming();
  test_quantified_nnf();
  test_congruence_closure_step();
  test_structural_skolemization();
  test_structural_cnf();
  test_definition_reparse();
  test_split_conflict();
  test_completion_writer();
  test_completion_citations();
  test_completion_slice();
  test_forward_shortcuts();
  test_order_shortcuts();
  test_order_instance();
  test_order_neutral();
  test_order_ancestors();
  test_completion_fold_choice();
  test_ground_index();
  test_wide_predicates();
  test_detachment_demands();
  printf("test_atp_proof_leaves: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
