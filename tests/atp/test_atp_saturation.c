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
// skips its fof record).  Also a lane's Vampire container and generation
// order option (fof_lane_vampire_order).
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
  // Under Vampire's generation order the clause that parks the hypothesis
  // is rewritten away later; the rewriting unit and the rewritten clause
  // are in the final set, so the hypothesis is still redundant.
  {"avatar_parked.p",  "--fof-sup=1 --fof-sup-only=sup-av --fol-select=4 --fol-sp=3 --fol-discount=1 --fol-avatar=1 --fol-vgen=1",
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

// A lane's .vorder runs Vampire's passive container without its literal
// ordering (THVM_FOL_VQ mode 2, under which a saturation still answers) and
// Vampire's generation order unless THVM_FOL_VQ / THVM_FOL_VGEN are set; a
// lane without it runs neither; .vq asks for the literal ordering
// (fof_lane_vampire_order). In a forked child, which exits with the number
// of failed cases.
static void check_lane_vampire_order(void) {
  static const struct {
    const char *vq, *vgen;
    u8          lane_vq, vorder, on, lit, gen;
  } k[] = {
    {NULL, NULL, 0u, 0u, 0u, 0u, 0u},
    {NULL, NULL, 0u, 1u, 1u, 0u, 1u},
    {NULL, NULL, 1u, 0u, 1u, 1u, 0u},
    {NULL, NULL, 1u, 1u, 1u, 1u, 1u},
    {"0",  "0",  0u, 1u, 0u, 0u, 0u},
    {"1",  NULL, 0u, 1u, 1u, 1u, 1u},
  };
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    thvm_init();
    int bad = 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
      if (k[i].vq != NULL) {
        setenv("THVM_FOL_VQ", k[i].vq, 1);
      } else {
        unsetenv("THVM_FOL_VQ");
      }
      if (k[i].vgen != NULL) {
        setenv("THVM_FOL_VGEN", k[i].vgen, 1);
      } else {
        unsetenv("THVM_FOL_VGEN");
      }
      FofPpCfg cfg;
      memset(&cfg, 0, sizeof cfg);
      cfg.vq = k[i].lane_vq;
      cfg.vorder = k[i].vorder;
      CnfState *s = cnf_init(64u);
      fof_lane_vampire_order(s, &cfg);
      if (s->vq_on != k[i].on || s->vq_lit != k[i].lit || (s->vgen != NULL) != k[i].gen) {
        printf("  FAIL lane-vampire-order case %zu: vq_on %u vq_lit %u vgen %d\n", i,
               s->vq_on, s->vq_lit, s->vgen != NULL);
        bad++;
      }
      cnf_free(s);
    }
    fflush(stdout);
    _exit(bad);
  }
  int wst = 0;
  waitpid(pid, &wst, 0);
  check(WIFEXITED(wst) && WEXITSTATUS(wst) == 0, "lane-vampire-order",
        "a lane's container, literal ordering or generation order");
}

int main(void) {
  check_lane_vampire_order();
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
  printf("test_atp_saturation: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
