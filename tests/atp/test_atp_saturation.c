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
  {"nonhorn_sat.p",    "--fol-select=19", "Satisfiable",         NULL},
  {"nonhorn_sat.p",    "--fol-select=19 --fol-rev-pol=1", NULL,  "Satisfiable"},
  {"nonhorn_sat.p",    "--fol-select=19 --fol-br=0", NULL,       "Satisfiable"},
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
    unsetenv("THVM_FOL_VGEN");
    unsetenv("THVM_FOL_PRC");
    FofPpCfg cfg;
    AtpSineOptions sine;
    if (!tptp_cfg_parse("nwc=0.68", &cfg, &sine) || cfg.nwc100 != 68u ||
        !tptp_cfg_parse("nwc=0.689", &cfg, &sine) || cfg.nwc100 != 68u ||
        !tptp_cfg_parse("nwc10=7", &cfg, &sine) || cfg.nwc100 != 70u ||
        !tptp_cfg_parse("nwc10=0", &cfg, &sine) || cfg.nwc100 != 0u ||
        tptp_cfg_parse("nwc=-1", &cfg, &sine) || tptp_cfg_parse("nwc=0", &cfg, &sine) ||
        tptp_cfg_parse("nwc=0.68x", &cfg, &sine) || tptp_cfg_parse("nwc=nan", &cfg, &sine) ||
        tptp_cfg_parse("nwc10=-1", &cfg, &sine)) {
      fprintf(stderr, "non-goal weight parsing mismatch\n");
      bad++;
    }
    setenv("THVM_FOL_NWC", "0.68", 1);
    CnfState *weighted = cnf_init(64u);
    if (weighted->nwc100 != 68u) {
      bad++;
    }
    cnf_free(weighted);
    unsetenv("THVM_FOL_NWC");
    if (tptp_cfg_parse("vorder=1,prc=2", &cfg, &sine) ||
        tptp_cfg_parse("vorder=1,prc=-1", &cfg, &sine)) {
      bad++;
    }
    static const struct {
      const char *spec;
      const char *env;
      u8          expect;
    } cases[] = {
      {"vorder=1,prc=1", NULL, 1u},
      {"vorder=1",       NULL, 0u},
      {"vorder=1,prc=0", NULL, 0u},
      {"vorder=1,prc=1", "0",  0u},
      {"vorder=1",       "1",  1u},
    };
    for (size_t i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
      if (cases[i].env != NULL) {
        setenv("THVM_FOL_PRC", cases[i].env, 1);
      } else {
        unsetenv("THVM_FOL_PRC");
      }
      if (!tptp_cfg_parse(cases[i].spec, &cfg, &sine)) {
        bad++;
        continue;
      }
      CnfState *s = cnf_init(64u);
      fof_lane_vampire_order(s, &cfg);
      if (s->vgen == NULL || s->vgen->prc != cases[i].expect) {
        printf("  FAIL partial redundancy in lane %zu\n", i);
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

// kbo_max_zero gives the precedence-maximal function symbol weight 0 unless
// it is a constant (Kernel/KBO.cpp:614-636): a binary maximum is zeroed as
// well as a unary one, a constant maximum leaves every weight alone, and a
// clausal lane skips the predicates.  In a forked child, which exits with
// the number of failed cases.
static void check_kbo_max_zero(void) {
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    thvm_init();
    int bad = 0;
    static PrProblem prp;
    static const u32 arity[3] = {2u, 1u, 0u};   // f/2, g/1, a/0
    static const u32 top[3]   = {0u, 1u, 2u};   // the maximal symbol per case
    for (u32 c = 0; c < 3u; c++) {
      memset(&prp, 0, sizeof prp);
      prp.n_syms = 3u;
      for (u32 k = 0; k < 3u; k++) {
        prp.syms[k].arity = arity[k];
        prp.precedence[PR_LABEL_BASE + k] = (k == top[c]) ? 9u : k + 1u;
      }
      for (int mode = PR_KMZ_OFF; mode <= PR_KMZ_NONCONSTANT; mode++) {
        pr_kws(&prp, "const", mode);
        for (u32 k = 0; k < 3u; k++) {
          u8 zero = k == top[c] &&
                    ((mode == PR_KMZ_UNARY && arity[k] == 1u) ||
                     (mode == PR_KMZ_NONCONSTANT && arity[k] != 0u));
          u32 want = zero ? 0u : 1u;
          if (prp.weights[PR_LABEL_BASE + k] != want) {
            printf("  FAIL kmz pr_kws mode %d case %u: symbol %u weight %u, want %u\n",
                   mode, c, k, prp.weights[PR_LABEL_BASE + k], want);
            bad++;
          }
        }
      }
    }
    // p(f(a, g(a))) with labels p = 4, f = 5, a = 6, g = 7; p precedes all.
    enum { P = 4, F = 5, A = 6, G = 7, NL = 8 };
    Term a = term_new_ctr(A, NULL, 0u);
    Term ga = term_new_ctr(G, &a, 1u);
    Term fa[2] = {a, ga};
    Term f = term_new_ctr(F, fa, 2u);
    FolLit lit = {.atom = term_new_ctr(P, &f, 1u), .sign = 0u};
    FolClause cl = {.lits = &lit, .n_lits = 1u};
    FolClause *cls[1] = {&cl};
    static const u32 fmax[3] = {F, G, A};
    for (u32 c = 0; c < 3u; c++) {
      u32 prec[NL], w[NL];
      for (u32 k = 0; k < NL; k++) {
        prec[k] = k;
        w[k] = 1u;
      }
      prec[P] = 20u;
      prec[fmax[c]] = 10u;
      fof_kbo_max_zero(cls, 1, NULL, prec, w, NL);
      for (u32 k = 0; k < NL; k++) {
        u32 want = (k == fmax[c] && k != A) ? 0u : 1u;
        if (w[k] != want) {
          printf("  FAIL kmz clausal case %u: label %u weight %u, want %u\n", c, k, w[k], want);
          bad++;
        }
      }
    }
    // The maximum h/1 = 3 occurs only in the input (preprocessing removed it,
    // as unfolding removes a definition): Vampire's signature still holds it,
    // so it takes the zero and f, g keep their weights.
    enum { H = 3 };
    Term ha = term_new_ctr(H, &a, 1u);
    FolLit hlit = {.atom = term_new_ctr(P, &ha, 1u), .sign = 0u};
    FolClause hcl = {.lits = &hlit, .n_lits = 1u};
    FolClause *hcls[1] = {&hcl};
    static const u8 hgoal[1] = {0u};
    FofInput in = {hcls, hgoal, 1};
    u32 prec[NL], w[NL];
    for (u32 k = 0; k < NL; k++) {
      prec[k] = k;
      w[k] = 1u;
    }
    prec[P] = 20u;
    prec[G] = 10u;
    prec[H] = 11u;
    fof_kbo_max_zero(cls, 1, &in, prec, w, NL);
    for (u32 k = 0; k < NL; k++) {
      u32 want = k == H ? 0u : 1u;
      if (w[k] != want) {
        printf("  FAIL kmz input case: label %u weight %u, want %u\n", k, w[k], want);
        bad++;
      }
    }
    fflush(stdout);
    _exit(bad);
  }
  int wst = 0;
  waitpid(pid, &wst, 0);
  check(WIFEXITED(wst) && WEXITSTATUS(wst) == 0, "kbo-max-zero",
        "the maximal non-constant function symbol at weight 0");
}

static void check_lrs_estimate(void) {
  const FofPpCfg *lanes[] = {&TPTP_UEQ_V25_28, &TPTP_UEQ_FOLLOW[UEQ_39]};
  for (u32 k = 0u; k < 2u; k++) {
    const FofPpCfg *lane = lanes[k];
    double limit = 4.0 * lane->lrs_horizon;
    u32 estimate = 0u;
    int pct = lane->lftc_explicit ? lane->lftc : -1;
    check(!fof_lrs_estimate(pct, 0, 0.049 * limit, 4, lane->lrs_horizon, 100u, &estimate),
          lane->name, "no estimate below five percent of the simulated limit");
    check(fof_lrs_estimate(pct, 0, 0.051 * limit, 4, lane->lrs_horizon, 100u, &estimate) &&
          estimate == 1860u, lane->name, "estimate against the simulated limit before one second");
  }

  // Two seconds of setup and eight of saturation. At 50 percent,
  // three seconds of saturation determine the observed throughput.
  u32 reach = 42u;
  check(!fof_lrs_estimate(50, 2, 2.999, 8, 0, 768, &reach) && reach == 42u, "lftc", "below");
  check(fof_lrs_estimate(50, 2, 3, 8, 0, 768, &reach) && reach == 1280u, "lftc", "equal");
  check(fof_lrs_estimate(50, 2, 3.001, 8, 0, 768, &reach) && reach == 1279u, "lftc", "above");
  check(fof_lrs_estimate(14, 2, 0.5, 8, 0, 256, &reach) && reach == 3840u, "lftc", "setup");
  check(!fof_lrs_estimate(0, 0, 0, 8, 0, 256, &reach), "lftc", "no sample");
  check(fof_lrs_estimate(0, 0, 0.5, 8, 0, 256, &reach) && reach == 3840u, "lftc", "zero");
  check(fof_lrs_estimate(0, 0, 1e-8, 8, 0, 256, &reach) && reach == ~0u, "lftc", "clamp");
  check(!fof_lrs_estimate(100, 2, 7.999, 8, 0, 256, &reach), "lftc", "whole budget");
  check(!fof_lrs_estimate(50, 2, 8, 8, 0, 256, &reach), "lftc", "deadline");
  check(!fof_lrs_estimate(0, 0, 9, 8, 0, 256, &reach), "lftc", "expired");
  check(!fof_lrs_estimate(-1, 2, 1, 8, 0, 256, &reach), "lftc", "ordinary warmup");
  check(fof_lrs_estimate(-1, 2, 1.001, 8, 0, 256, &reach), "lftc", "ordinary ready");
  check(fof_lrs_estimate(-1, 0, 2, 8, 2, 256, &reach) && reach == 1792u, "sil", "doubled wall");
  check(!fof_lrs_estimate(50, 2, 3, 8, 2, 768, &reach), "sil", "first check against sil");
  check(fof_lrs_estimate(50, 2, 7, 8, 2, 768, &reach) && reach == 987u, "sil", "past half of sil");
  check(!fof_lrs_estimate(-1, 0, 9, 8, 2, 256, &reach), "sil", "lane over");
  check(!fof_lrs_estimate(-1, 0, 2, 8, 0.2, 256, &reach), "sil", "short horizon spent");
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--lftc") == 0) {
    check_lrs_estimate();
    printf("test_atp_saturation --lftc: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
  check_kbo_max_zero();
  if (argc == 2 && strcmp(argv[1], "--kmz") == 0) {
    printf("test_atp_saturation --kmz: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
  }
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
  check_lrs_estimate();
  printf("test_atp_saturation: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
