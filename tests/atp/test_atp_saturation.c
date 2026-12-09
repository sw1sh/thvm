// FindProof's Satisfiable / CounterSatisfiable claims from a saturation
// (docs/ATP/saturation.md): the clausal pre-pass on non-Horn input, the
// equational engine on the ifeq encoding of Horn input, and the refusals:
// the or-encoding without the pre-pass, a knob off the claim's
// configuration, a multi-goal conjunction; under AVATAR, clauses parked as
// redundant (avatar_parked.p).  Direct runs of the problems in
// tests/atp/data/saturation/, each in a forked child.  The soundness cases
// are self_overlap.p (a clausal saturation that skips an equation's overlap
// with itself claims a model of it), multi_goal_ueq.p (the engine's
// conjunction of goals saturates on an unsatisfiable problem) and the
// rebound_*.p theorems (a clausifier that merges two binders of one name
// saturates) and fof_off_mixed.p under --fof=0 (the unit-equality reader
// skips its fof record).  It also checks the clause list --fol-fde
// loads (fof_fde_unused, Vampire's fde=unused) directly.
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

// FindProof's SZS status for a direct run over path with the extra flags
// (space-separated, NULL for none), or "" when it prints none.
static void run_status(const char *path, const char *flag, char *status,
                       size_t cap) {
  status[0] = '\0';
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
    char *argv[16] = {(char *)"FindProof", (char *)"--szs", (char *)"--wall=20"};
    int argc = 3;
    char flags[512];
    snprintf(flags, sizeof flags, "%s", flag != NULL ? flag : "");
    for (char *t = strtok(flags, " "); t != NULL && argc < 14; t = strtok(NULL, " ")) {
      argv[argc++] = t;
    }
    argv[argc++] = (char *)path;
    argv[argc] = NULL;
    int rc = findproof_main(argc, argv);
    fflush(stdout);
    _exit(rc);
  }
  close(fd[1]);
  char buf[16384];
  size_t n = 0;
  for (;;) {
    char sink[4096];
    ssize_t r = read(fd[0], sink, sizeof sink);
    if (r <= 0) {
      break;
    }
    size_t keep = (size_t)r;
    if (keep > sizeof buf - 1 - n) {
      keep = sizeof buf - 1 - n;
    }
    memcpy(buf + n, sink, keep);
    n += keep;
  }
  buf[n] = '\0';
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
  const char *s = strstr(buf, "SZS status ");
  if (s != NULL) {
    s += strlen("SZS status ");
    size_t l = strcspn(s, " \n");
    snprintf(status, cap, "%.*s", (int)l, s);
  }
}

typedef struct {
  const char *file;
  const char *flag;
  const char *want;     // the status, or NULL with avoid set
  const char *avoid;    // a status the run must not print
} RunCase;

static const RunCase k_runs[] = {
  {"horn_sat.p",       NULL,            "Satisfiable",        NULL},
  {"horn_csat.p",      NULL,            "CounterSatisfiable", NULL},
  {"horn_unsat.p",     NULL,            "Unsatisfiable",      NULL},
  {"nonhorn_sat.p",    NULL,            "Satisfiable",        NULL},
  {"nonhorn_sat.p",    "--proof",       "Satisfiable",        NULL},
  {"nonhorn_sat.p",    "--fol-avatar=1","Satisfiable",        NULL},
  {"nonhorn_csat.p",   NULL,            "CounterSatisfiable", NULL},
  {"nonhorn_csat.p",   "--fol-avatar=1","CounterSatisfiable", NULL},
  {"nonhorn_unsat.p",  NULL,            "Unsatisfiable",      NULL},
  {"nonhorn_unsat.p",  "--fol-avatar=1","Unsatisfiable",      NULL},
  // Clauses parked by a conditional simplification whose clause is in the
  // final saturated set are redundant: the AVATAR saturation certifies.
  {"avatar_parked.p",  "--fof-sup=1 --fof-sup-only=sup-av --fol-select=4 --fol-sp=3 --fol-discount=1 --fol-avatar=1",
                                        "Satisfiable",        NULL},
  // Incomplete clausal restrictions must refuse saturation claims.
  {"nonhorn_sat.p",    "--fol-br=0",    NULL,                 "Satisfiable"},
  {"nonhorn_sat.p",    "--fol-rev-pol=1", NULL,               "Satisfiable"},
  {"self_overlap.p",   NULL,            "Unsatisfiable",      NULL},
  {"rebound_or.p",     NULL,            "Theorem",            NULL},
  {"rebound_nested.p", NULL,            "Theorem",            NULL},
  // The or-encoding alone: sound for refutations, no case split.
  {"nonhorn_sat.p",    "--fof-sat=0",   NULL,                 "Satisfiable"},
  {"nonhorn_csat.p",   "--fof-sat=0",   NULL,                 "CounterSatisfiable"},
  // A knob off the claim's configuration, lossy or not.
  {"horn_sat.p",       "--max-cp-queue=100000", NULL,         "Satisfiable"},
  {"multi_goal_ueq.p", NULL,            NULL,                 "Satisfiable"},
  // The unit-equality reader alone skips the fof record.
  {"fof_off_mixed.p",  NULL,            "Unsatisfiable",      NULL},
  {"fof_off_mixed.p",  "--fof=0",       NULL,                 "Satisfiable"},
};

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/saturation/%s", dirlen,
           (slash != NULL) ? src : ".", file);
}

static FolClause *fde_unit_eq(Term l, Term r) {
  FolClause *c = fol_clause_new(1u);
  Term kids[2] = {l, r};
  c->lits[0] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, kids, 2u), .sign = 0u};
  return c;
}

static Term fde_t(u32 lab, u32 n, Term x, Term y) {
  Term kids[2] = {x, y};
  return term_new_ctr(lab, kids, n);
}

// --fol-fde=1 (fof_fde_unused, Vampire's fde=unused): the first unit
// definition of each function is dropped while its function occurs
// nowhere else, h's here and then k's, which only h's used; f's and e's
// load first; f's second definition, the non-definitions and the
// dropped definitions keep their places.  Outside the cone (keep), e's
// only other use goes and its definition with it.
static void test_fde_unused(void) {
  thvm_init();
  enum { F = 100, G, H, K, A, B, E, P, Q };
  Term x0 = term_new_fvr(0u), x1 = term_new_fvr(1u);
  Term a = fde_t(A, 0u, 0, 0), b = fde_t(B, 0u, 0, 0), e = fde_t(E, 0u, 0, 0);
  FolClause *cls[8];
  cls[0] = fde_unit_eq(fde_t(F, 2u, x0, x1), fde_t(G, 1u, x0, 0));
  cls[1] = fol_clause_new(1u);
  cls[1]->lits[0] = (FolLit){.atom = fde_t(P, 1u, fde_t(F, 2u, a, e), 0), .sign = 0u};
  cls[2] = fde_unit_eq(fde_t(H, 1u, x0, 0), fde_t(K, 2u, x0, x0));
  cls[3] = fde_unit_eq(fde_t(K, 2u, x0, x1), fde_t(G, 1u, x1, 0));
  cls[4] = fde_unit_eq(fde_t(F, 2u, x0, x1), fde_t(G, 1u, x1, 0));
  cls[5] = fol_clause_new(2u);
  cls[5]->lits[0] = (FolLit){.atom = fde_t(Q, 1u, x0, 0), .sign = 1u};
  cls[5]->lits[1] = (FolLit){.atom = fde_t(FOL_LAB_EQ, 2u, x0, a), .sign = 0u};
  cls[6] = fde_unit_eq(fde_t(G, 1u, a, 0), b);
  cls[7] = fde_unit_eq(e, a);
  u8 drop[8] = {0};
  int *order = fof_fde_unused(cls, 8, NULL, drop);
  const int want[8] = {0, 7, 1, 2, 3, 4, 5, 6};
  const u8 want_drop[8] = {0, 0, 1, 1, 0, 0, 0, 0};
  check(order != NULL && memcmp(order, want, sizeof want) == 0, "fde",
        "order 0 7 1 2 3 4 5 6");
  check(memcmp(drop, want_drop, sizeof drop) == 0, "fde", "drops h's and k's definitions");
  free(order);
  u8 keep[8] = {1, 0, 1, 1, 1, 1, 1, 1};
  u8 drop2[8] = {0};
  order = fof_fde_unused(cls, 8, keep, drop2);
  const int want2[8] = {0, 1, 2, 3, 4, 5, 6, 7};
  const u8 want_drop2[8] = {0, 0, 1, 1, 0, 0, 0, 1};
  check(order != NULL && memcmp(order, want2, sizeof want2) == 0, "fde",
        "cone: order 0 1 2 3 4 5 6 7");
  check(memcmp(drop2, want_drop2, sizeof drop2) == 0, "fde",
        "cone: drops e's definition too");
  free(order);
  for (int i = 0; i < 8; i++) {
    fol_clause_free(cls[i]);
  }
}

int main(void) {
  for (size_t i = 0; i < sizeof k_runs / sizeof k_runs[0]; i++) {
    const RunCase *c = &k_runs[i];
    char path[1024];
    data_path(c->file, path, sizeof path);
    char status[64];
    run_status(path, c->flag, status, sizeof status);
    printf("  %-17s %-24s %s\n", c->file, c->flag != NULL ? c->flag : "",
           status[0] != '\0' ? status : "(no status)");
    char what[200];
    if (c->want != NULL) {
      snprintf(what, sizeof what, "status %s, want %s", status, c->want);
      check(strcmp(status, c->want) == 0, c->file, what);
    } else {
      snprintf(what, sizeof what, "status %s, must not be %s", status,
               c->avoid);
      check(strcmp(status, c->avoid) != 0, c->file, what);
    }
  }
  test_fde_unused();
  printf("test_atp_saturation: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
