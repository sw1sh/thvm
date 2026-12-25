#include "wl/THVMLink/CSource/thvmlink.c"

static int check(int ok, const char *what) {
  if (!ok) {
    fprintf(stderr, "clausifier reload: %s\n", what);
  }
  return ok;
}

static int test_cnf_restart(void) {
  TptpCnfInfo horn = {.pred = 1};
  TptpCnfInfo mixed = {.eq = 1, .pred = 1, .nonhorn = 1};
  Fmb saved = {.resumable = 1, .cur_n = 6u, .nopen = 2u, .resume_phase = FMB_RESUME_SOLVE};
  int ok = check(tptp_cnf_restart(horn, 12, &saved) == 6u, "retry the current open Horn size");
  ok &= check(!tptp_cnf_restart(horn, 128, &saved), "keep a large saved grounding");
  ok &= check(!tptp_cnf_restart(mixed, 32, &saved), "skip non-Horn open sizes");
  saved.nopen = 0u;
  ok &= check(!tptp_cnf_restart(horn, 12, &saved), "no passed size");
  saved.refuted_n = 5u;
  ok &= check(tptp_cnf_restart(mixed, 32, &saved) == 2u, "alternate ordering after a long climb");
  saved.resume_phase = FMB_RESUME_VERIFY;
  ok &= check(!tptp_cnf_restart(mixed, 32, &saved), "keep the unchecked candidate");
  saved.resume_phase = FMB_RESUME_SORTS;
  ok &= check(!tptp_cnf_restart(mixed, 32, &saved), "keep the multi-sorted search");
  saved.resume_phase = FMB_RESUME_GROUND;
  saved.resumable = 0;
  ok &= check(!tptp_cnf_restart(mixed, 32, &saved), "do not retry a refused input");
  return !ok;
}

static int test_lane_generator(void) {
  const struct {
    const char *spec;
    const char *env;
    u8          gen;
    u8          queue;
  } cases[] = {
    {"cfg:sup=1",                 NULL, 0, 0},
    {"cfg:vgen=1",                NULL, 1, 0},
    {"cfg:sup=1,vgen=1,fdi=3",    NULL, 1, 0},
    {"cfg:sup=1",                 NULL, 0, 0},
    {"cfg:vorder=1",              NULL, 1, 2},
    {"cfg:vorder=1,vgen=0",       NULL, 0, 2},
    {"cfg:vq=1,vgen=1",           NULL, 1, 1},
    {"cfg:vgen=0,vq=1,vorder=1",  "1",  0, 1},
    {"cfg:sup=1",                 "1",  1, 0},
    {"cfg:vgen=1",                "0",  1, 0},
    {"cfg:vorder=1",              "0",  0, 2},
    {"cfg:sup=1",                 NULL, 0, 0},
  };
  unsetenv("THVM_FOL_VQ");
  int ok = 1;
  for (size_t i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
    if (cases[i].env) {
      setenv("THVM_FOL_VGEN", cases[i].env, 1);
    } else {
      unsetenv("THVM_FOL_VGEN");
    }
    const FofPpCfg *lane = tptp_lane_by_name(cases[i].spec);
    if (!check(lane != NULL, cases[i].spec)) {
      ok = 0;
      continue;
    }
    u32 before = g_fol_eq_sym;
    CnfState *s = cnf_init(16u);
    if (!check(s != NULL, "generator fixture state")) {
      return 1;
    }
    fof_lane_vampire_order(s, lane);
    u8 queue = !s->vq_on ? 0u : s->vq_lit_requested ? 1u : 2u;
    ok &= check((s->vgen != NULL) == cases[i].gen && queue == cases[i].queue &&
                g_fol_eq_sym == before + cases[i].gen, cases[i].spec);
    cnf_free(s);
    const char *env = getenv("THVM_FOL_VGEN");
    ok &= check(g_fol_eq_sym == before &&
                (env ? cases[i].env && !strcmp(env, cases[i].env) : !cases[i].env),
                "generation order escaped its clause state");
  }
  const FofPpCfg *restricted = tptp_lane_by_name("cfg:rnwc=1,nwc=0.5");
  ok &= check(restricted && restricted->rnwc && restricted->nwc100 == 50u,
              "restricted non-goal coefficient");
  restricted = tptp_lane_by_name("cfg:rnwc=0");
  ok &= check(restricted && !restricted->rnwc && TPTP_UEQ_V25_23.rnwc,
              "explicit and scheduled non-goal restrictions");
  const char *bad[] = {"cfg:rnwc=2", "cfg:rnwc=-1", "cfg:rnwc=", "cfg:vgen=", "cfg:vgen=-1", "cfg:vgen=2", "cfg:vgen=on", "cfg:vgen=1x",
                       "cfg:sup=1,vorder=1,vgen=0,fdi=4", "cfg:vgen=1,sup=0,fdi=3"};
  for (size_t i = 0u; i < sizeof bad / sizeof bad[0]; i++) {
    ok &= check(tptp_lane_by_name(bad[i]) == NULL, bad[i]);
  }
  return ok ? 0 : 1;
}

static int test_ueq_slots(void) {
  const char *axioms =
      "cnf(u,axiom,i(i(X))=X).\n"
      "cnf(f,axiom,f(X,e)=X).\n";
  const char *facts =
      "cnf(a,axiom,f(a,a)=e).\n"
      "cnf(b,axiom,e=f(b,b)).\n";
  const char *goal = "cnf(g,negated_conjecture,f(a,b)!=f(b,a)).\n";
  const struct {
    const char *first;
    const char *last;
    int         retry;
    double      lpo;
  } cases[] = {
    {axioms, facts, 2, 0.24},
    {axioms, "cnf(a,axiom,f(X,X)=i(X)).\ncnf(b,axiom,h(X)=e).\n", 1, 0.24},
    {axioms, "cnf(a,axiom,f(a,a)=e).\ncnf(b,axiom,i(b)=b).\n", 0, 0.80},
    {"cnf(u,axiom,f(i(X),X)=X).\ncnf(f,axiom,f(X,e)=X).\n",
     "cnf(a,axiom,h(X,X)=e).\ncnf(b,axiom,h(f(X,X),X)=X).\n", 1, 0.24},
    {"cnf(u,axiom,m(X,X)=X).\ncnf(f,axiom,f(X,e)=X).\n", facts, 0, 0.24},
    {axioms, "cnf(u2,axiom,h(X,X,Y,Z)=Y).\n", 0, 1.50},
    {axioms, "cnf(a,axiom,f(X,i(X))=e).\ncnf(b,axiom,f(i(X),X)=e).\n"
             "cnf(c,axiom,i(f(X,Y))=f(i(Y),i(X))).\ncnf(d,axiom,i(e)=e).\ncnf(e,axiom,f(e,X)=X).\n", 0, 0.24},
    {axioms, facts, 2, 0.24}
  };
  int ok = 1;
  for (size_t j = 0; j < sizeof cases / sizeof cases[0]; j++) {
    char input[1024];
    snprintf(input, sizeof input, "%s%s%s", cases[j].first, cases[j].last, goal);
    TptpSlice list[128];
    g_tptp_slices = list;
    g_tptp_slices_max = 128;
    g_tptp_nslices = 0;
    size_t len = 0;
    char *result = tptp_solve_text("slots.p", input, 20.0,
                                   (TptpSolveOptions){.naming_threshold = -1}, &len);
    g_tptp_slices = NULL;
    int n = g_tptp_nslices;
    g_tptp_slices_max = g_tptp_nslices = 0;
    ok &= check(result != NULL && !strcmp(result, "Slices\n"), "list unit search slots");
    free(result);
    int fmb = -1, lpo = -1, main = -1, retry = -1, seen = 0;
    for (int i = 0; i < n; i++) {
      if (!strcmp(list[i].name, "fmb")) {
        fmb = i;
      } else if (!strcmp(list[i].name, "ueq-v25-30")) {
        lpo = i;
        const FofPpCfg *cfg = list[i].cfg;
        ok &= check(cfg && cfg->lrs_joint == 2 && cfg->lrs_admission &&
                    !cfg->lrs_weight_only && !cfg->lrs_retroactive &&
                    cfg->lftc_explicit && cfg->lftc == 5,
                    "estimate both age and weight on admission in entry 30");
      } else if (!strcmp(list[i].name, "ueq-v25-28")) {
        main = i;
      } else if (!strcmp(list[i].name, "ueq-v25-39")) {
        if (++seen == 1) {
          ok &= check(list[i].sec > 0.35 && list[i].sec <= 0.36, "keep first goal guessing probe");
        } else if (seen == 2) {
          retry = i;
        }
      }
    }
    ok &= check(fmb >= 0 && lpo > fmb && main > lpo && retry > lpo &&
                fabs(list[lpo].sec - cases[j].lpo) < 0.01,
                "reserve the model search and extend LPO on conditional inputs");
    int kind = retry < 0 ? -1 : retry < main ? 2 : retry == main + 1 ? 1 : 0;
    if (!check(kind == cases[j].retry && seen == 2,
               "place goal guessing from the original unit formulas")) {
      fprintf(stderr, "fixture %zu got %d from %d slices, expected %d\n", j, kind, seen, cases[j].retry);
      ok = 0;
    }
    if (kind > 0) {
      ok &= check(fabs(list[retry].sec - 7.0) < 0.01,
                  "goal guessing retry length");
    }
  }
  return ok ? 0 : 1;
}

static int test_portfolio_text(void) {
  const char *input = "cnf(ax,axiom,f(X) = X).\ncnf(goal,negated_conjecture,f(a) != a).\n";
  TContext *ctx = CURRENT_CTX;
  for (int i = 0; i < 2; i++) {
    size_t len = 0;
    const char *path = i == 0 ? "fixture.p" : "input";
    char *result = tptp_solve_text(path, input, 5.0,
                                   (TptpSolveOptions){.naming_threshold = -1}, &len);
    int ok = check(result != NULL && len == strlen(result) &&
                   strncmp(result, "Unsatisfiable\n", 14) == 0, "C portfolio status and length");
    ok &= check(result != NULL && strstr(result, i == 0 ? "file('fixture.p'," : "file('input',") != NULL,
                "each invocation uses its own problem path");
    ok &= check(CURRENT_CTX == ctx && !g_embedded_active && !g_embedded_bytes,
                "return the heap and free portfolio scratch between calls");
    free(result);
    if (!ok) {
      return 1;
    }
  }
  return 0;
}

static int test_fresh_reload(void) {
  g_embedded_active = 1;
  pc_sym_reset();
  u32 f = fof_vpp_fresh(NULL, "sF0", 0u, 0u);
  u32 p = fof_vpp_fresh(NULL, "sP0", 1u, 1u);
  int ok = check(f == PC_LAB_BASE && p == f + 1u &&
                 fof_vpp_fresh(NULL, "sF0", 0u, 0u) == f &&
                 fof_vpp_fresh(NULL, "sP0", 1u, 1u) == p,
                 "a retry in one signature must reuse its generated symbols");
  tptp_reset();
  embedded_alloc_reset();
  g_embedded_active = 1;
  ok &= check(pc_intern("sF0") == f && pc_intern("sP0") == p,
              "the next input must reuse both numeric labels");
  ok &= check(fof_vpp_fresh(NULL, "sF0", 0u, 0u) == 0u &&
              fof_vpp_fresh(NULL, "sP0", 1u, 1u) == 0u,
              "a new signature must protect user symbols at reused labels");
  tptp_reset();
  embedded_alloc_reset();
  return ok ? 0 : 1;
}

static int test_clausifier(void) {
  static const char input[] =
    "fof(a1, axiom, ![X]: (p(X) | (q1(X) & q2(X) & q3(X)) |"
    " (r1(X) & r2(X) & r3(X)))).\n"
    "fof(a2, axiom, ![X]: ((a(X) | b(X)) <=> (c(X) & (d(X) | e(X))))).\n"
    "fof(a3, axiom, ~p(k)).\n"
    "fof(a4, axiom, ~r2(k)).\n"
    "fof(a5, axiom, a(k)).\n"
    "fof(goal, conjecture, q3(k) & c(k)).\n";

  unsetenv("THVM_ATP_FOF_VNM");
  unsetenv("THVM_ATP_FOF_NM");
  unsetenv("THVM_ATP_FOF_SAT");
  g_tptp_t0 = cli_wall_now();
  g_tptp_trace = 1;
  double deadline = g_tptp_t0 + 8.0;
  g_tptp_raw_pre = tptp_sys_strdup(input);
  g_cli_probpath = "reload.p";
  u8 flags[] = {0, 0, 1, 1, 1, 1};
  g_tptp_raw_nrec = sizeof flags;
  g_tptp_raw_in_main = flags;
  g_tptp_raw_has_inc = 1;

  FolClause **clauses = NULL;
  u8 *goals = NULL;
  int count = 0;
  char *pre = NULL;
  const char *early = NULL;
  u64 heap_base = 0u;
  g_tptp_load.heap_base = &heap_base;
  if (!check(g_tptp_raw_pre != NULL &&
             tptp_load_phase(g_tptp_raw_pre, 0, 0, 0, 0, 0, (FofRelevance){0}, deadline,
                             &pre, &clauses, &goals, &count, &early),
             "initial phase load failed")) {
    return 1;
  }
  int owned = 0;
  for (EmbeddedAlloc *a = g_embedded_alloc; a != NULL; a = a->link.next) {
    owned |= (u8 *)(a + 1) == g_tp_rec_in_main;
  }
  if (!check(owned && g_tp_nrec_main == sizeof flags &&
             memcmp(g_tp_rec_in_main, flags, sizeof flags) == 0,
             "the reloaded include flags belong to this phase") ||
      !check(strcmp(g_cli_probpath, "reload.p") == 0, "a reload preserves the citation path")) {
    return 1;
  }
  heap_base = HEAP_NEXT;
  int initial_count = count;
  const FofPpCfg ordinary = {
    .name = "ordinary", .sup = 1, .fsr = 1, .goal_tier = -1, .sine = -1,
    .awr_age = 1, .awr_wt = 1,
  };
  TptpSolveOptions options = {0};
  int r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  if (!check(r == 1 && g_cli_prepass_proof != NULL, "ordinary reference proof missing")) {
    return 1;
  }
  char *reference = tptp_sys_strdup(g_cli_prepass_proof);
  u32 steps = g_fof_pp_steps;
  const FofPpCfg *custom = tptp_lane_by_name("sup-newcnf");
  if (!check(reference != NULL && custom != NULL, "reference or named lane missing")) {
    return 1;
  }
  setenv("THVM_ATP_FOF_SAT", "0", 1);
  r = tptp_run_cfg(clauses, goals, count, custom, deadline, deadline, options, heap_base);
  unsetenv("THVM_ATP_FOF_SAT");
  int ok = check(r == 0 && fof_cnf_mode() == FOF_CNF_PG &&
                 fof_naming_threshold() == 8u && count == initial_count,
                 "an undecided custom lane must restore the phase input");
  const char *specs[] = {
    "cfg:select=0,sup=1,cnf=2,nm=2",
    "cfg:select=0,sup=1,cnf=3,nm=0",
    "cfg:select=0,sup=1,vgen=1",
    "cfg:select=0,sup=1,vorder=1,vgen=0",
    "cfg:select=0,sup=1",
  };
  for (size_t i = 0; i < sizeof specs / sizeof specs[0]; i++) {
    u32 before = g_fol_eq_sym;
    const FofPpCfg *lane = tptp_lane_by_name(specs[i]);
    if (!check(lane != NULL, "explicit clausifier lane missing")) {
      return 1;
    }
    setenv("THVM_ATP_FOF_SAT", "1", 1);
    r = tptp_run_cfg(clauses, goals, count, lane, deadline, deadline, options, heap_base);
    unsetenv("THVM_ATP_FOF_SAT");
    ok &= check(r == 0 && g_fof_pp_steps == 1u && g_fol_eq_sym == before &&
                fof_cnf_mode() == FOF_CNF_PG &&
                fof_naming_threshold() == 8u && count == initial_count,
                "one-step explicit lane must restore the phase clausifier and threshold");
  }
  FofPpCfg bounded = ordinary;
  bounded.name = "clause-bounds";
  bounded.max_lits = FOL_MAX_LITS;
  bounded.max_vars = FOL_RENAME_OFFSET;
  setenv("THVM_ATP_FOF_SAT", "1", 1);
  r = tptp_run_cfg(clauses, goals, count, &bounded, deadline, deadline, options, heap_base);
  unsetenv("THVM_ATP_FOF_SAT");
  ok &= check(r == 0 && g_fof_pp_steps == 1u && g_fol_lit_limit == FOL_WIDE_LITS,
              "an undecided wide lane must restore the literal limit");
  r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  ok &= check(r == 1 && g_fof_pp_steps == steps && g_cli_prepass_proof != NULL &&
              strcmp(g_cli_prepass_proof, reference) == 0,
              "the later ordinary lane must reproduce its original proof");
  if (ok) {
    printf("ordinary lane restored %d clauses and its %u-step proof\n", count, steps);
  }
  tptp_sys_free(reference);
  tptp_sys_free(g_tptp_raw_pre);
  g_tptp_raw_pre = NULL;
  g_tptp_raw_nrec = 0;
  g_tptp_raw_in_main = NULL;
  g_tptp_raw_has_inc = 0;
  g_cli_probpath = "input";
  tptp_reset();
  embedded_alloc_reset();
  return ok ? 0 : 1;
}

static int test_erd_reload(void) {
  static const char input[] =
    "fof(ax, axiom, ![X]: (X = c => p(X))).\n"
    "fof(goal, conjecture, p(c)).\n";
  const FofPpCfg ordinary = {
    .name = "ordinary-erd", .select = CNF_SELECT_NEGATIVE, .sup = 1,
    .sine = -1, .goal_tier = -1, .awr_age = 1, .awr_wt = 1,
  };
  TptpSolveOptions options = {0};
  FolClause **clauses = NULL;
  u8 *goals = NULL;
  int count = 0;
  char *pre = NULL;
  const char *early = NULL;
  u64 heap_base = 0u;
  char *reference = NULL, *before_erd = NULL, *after_erd = NULL;
  int ok = 0;

  g_tptp_t0 = cli_wall_now();
  g_tptp_trace = 1;
  double deadline = g_tptp_t0 + 8.0;
  g_tptp_raw_pre = tptp_sys_strdup(input);
  g_tptp_load = (TptpLoad){.heap_base = &heap_base};
  if (!check(g_tptp_raw_pre != NULL &&
             tptp_load_phase(g_tptp_raw_pre, 0, 0, 0, 0, 0, (FofRelevance){0}, deadline,
                             &pre, &clauses, &goals, &count, &early),
             "initial ERD phase load failed")) {
    goto done;
  }
  heap_base = HEAP_NEXT;
  int initial_count = count;
  if (!check(g_fof_erd_off == 0 && count == 2 && clauses[0]->n_lits == 1u &&
             g_prov_cnf != NULL && g_prov_ncnf == count &&
             g_prov_cnf[0].pre != NULL && strstr(g_prov_cnf[0].pre, "!=") != NULL &&
             g_prov_cnf[0].text != NULL && strcmp(g_prov_cnf[0].text, "p(c)") == 0,
             "ordinary ERD must replace the input disequality and keep its lineage")) {
    goto done;
  }
  before_erd = tptp_sys_strdup(g_prov_cnf[0].pre);
  after_erd = tptp_sys_strdup(g_prov_cnf[0].text);

  int r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  if (!check(r == 1 && g_cli_prepass_proof != NULL &&
             strstr(g_cli_prepass_proof, "inference(equality_resolution_with_deletion") != NULL,
             "ordinary reference proof must cite input ERD")) {
    goto done;
  }
  reference = tptp_sys_strdup(g_cli_prepass_proof);
  u32 steps = g_fof_pp_steps;
  const FofPpCfg *lane = tptp_lane_by_name(
    "cfg:select=1,sup=1,avatar=0,erd_off=1,der=0,input_eq_resolution=0");
  if (!check(reference != NULL && before_erd != NULL && after_erd != NULL &&
             lane != NULL && lane->erd_off == 1u && lane->der == 0u &&
             lane->input_eq_resolution == 0u,
             "ERD reload reference or explicit lane missing")) {
    goto done;
  }

  setenv("THVM_ATP_FOF_SAT", "0", 1);
  r = tptp_run_cfg(clauses, goals, count, lane, deadline, deadline, options, heap_base);
  unsetenv("THVM_ATP_FOF_SAT");
  ok = check(r == 0 && g_fof_pp_steps == 0u && g_fof_erd_off == 0 &&
             count == initial_count && clauses[0]->n_lits == 1u &&
             g_prov_cnf != NULL && g_prov_ncnf == count &&
             g_prov_cnf[0].pre != NULL && strcmp(g_prov_cnf[0].pre, before_erd) == 0 &&
             g_prov_cnf[0].text != NULL && strcmp(g_prov_cnf[0].text, after_erd) == 0,
             "an undecided ERD-off lane must restore the exact ordinary input lineage");
  if (ok) {
    r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
    ok = check(r == 1 && g_fof_pp_steps == steps && g_cli_prepass_proof != NULL &&
               strcmp(g_cli_prepass_proof, reference) == 0,
               "the later ordinary ERD lane must reproduce its original proof");
  }
  if (ok) {
    printf("ordinary ERD lane restored %d clauses and its %u-step proof\n", count, steps);
  }

done:
  tptp_sys_free(reference);
  tptp_sys_free(before_erd);
  tptp_sys_free(after_erd);
  tptp_sys_free(g_tptp_raw_pre);
  g_tptp_raw_pre = NULL;
  tptp_reset();
  embedded_alloc_reset();
  return ok ? 0 : 1;
}

static const ProvRec *updr_lineage(void) {
  if (g_oe_nform < 2) {
    return NULL;
  }
  int rec = g_oe_form[1].provenance;
  if (rec < 0 || rec >= g_prov_nrec) {
    return NULL;
  }
  const ProvRec *pd = &g_prov_rec[rec];
  return pd->pd_on && pd->pd != NULL && strcmp(pd->name, "pd") == 0 ? pd : NULL;
}

static int test_updr_reload(void) {
  static const char input[] =
    "fof(fd, axiom, ![X]: f(X)=h(X,X)).\n"
    "fof(pd, axiom, ![X]: (p(X) <=> q(X))).\n"
    "fof(extra, axiom, spare(a)).\n"
    "fof(src, axiom, ![X]: q(h(X,X))).\n"
    "fof(goal, conjecture, p(f(a))).\n";
  const FofPpCfg ordinary = {
    .name = "ordinary-updr", .sup = 1,
    .sine = -1, .goal_tier = -1, .awr_age = 1, .awr_wt = 1,
  };
  const TptpSolveOptions options = {0};
  FolClause **clauses = NULL;
  u8 *goals = NULL;
  int count = 0;
  char *pre = NULL;
  const char *early = NULL;
  u64 heap_base = 0u;
  char *reference = NULL, *half = NULL;
  int ok = 0;

  g_tptp_t0 = cli_wall_now();
  g_tptp_trace = 1;
  double deadline = g_tptp_t0 + 8.0;
  g_tptp_raw_pre = tptp_sys_strdup(input);
  g_tptp_load = (TptpLoad){.heap_base = &heap_base};
  if (!check(g_tptp_raw_pre != NULL &&
             tptp_load_phase(g_tptp_raw_pre, 0, 0, 0, 0, 0, (FofRelevance){0}, deadline,
                             &pre, &clauses, &goals, &count, &early),
             "initial UPDR phase load failed")) {
    goto done;
  }
  heap_base = HEAP_NEXT;
  int initial_count = count;
  const ProvRec *pd = updr_lineage();
  if (!check(g_fof_updr_off == 0 && g_fof_erd_off == 0 && pd != NULL,
             "ordinary UPDR must retain the used half and its source")) {
    goto done;
  }
  half = tptp_sys_strdup(pd->pd);
  int r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  if (!check(r == 1 && g_cli_prepass_proof != NULL &&
             strstr(g_cli_prepass_proof, "inference(unused_predicate_definition_removal") != NULL,
             "ordinary reference proof must cite the predicate-definition half")) {
    goto done;
  }
  reference = tptp_sys_strdup(g_cli_prepass_proof);
  u32 steps = g_fof_pp_steps;
  const FofPpCfg *lane = tptp_lane_by_name(
    "cfg:select=0,sup=1,avatar=0,updr_off=1,erd_off=1");
  if (!check(reference != NULL && half != NULL && lane != NULL &&
             lane->updr_off == 1u && lane->erd_off == 1u,
             "UPDR reload reference or explicit lane missing")) {
    goto done;
  }

  setenv("THVM_ATP_FOF_SAT", "1", 1);
  r = tptp_run_cfg(clauses, goals, count, lane, deadline, deadline, options, heap_base);
  unsetenv("THVM_ATP_FOF_SAT");
  pd = updr_lineage();
  ok = check(r == 0 && g_fof_pp_steps == 1u && g_fof_updr_off == 0 && g_fof_erd_off == 0 &&
             count == initial_count && pd != NULL && strcmp(pd->pd, half) == 0,
             "an undecided UPDR-off and ERD-off lane must restore the ordinary input lineage");
  if (ok) {
    r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
    ok = check(r == 1 && g_fof_pp_steps == steps && g_cli_prepass_proof != NULL &&
               strcmp(g_cli_prepass_proof, reference) == 0,
               "the later ordinary UPDR lane must reproduce its original proof");
  }
  if (ok) {
    printf("ordinary UPDR lane restored %d clauses and its %u-step proof\n", count, steps);
  }

done:
  tptp_sys_free(reference);
  tptp_sys_free(half);
  tptp_sys_free(g_tptp_raw_pre);
  g_tptp_raw_pre = NULL;
  tptp_reset();
  embedded_alloc_reset();
  return ok ? 0 : 1;
}

static int test_theory_axioms(const char *input, int mode, int print_proof) {
  const FofPpCfg ordinary = {
    .name = "ordinary-tfa", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sup = 1,
    .smt = 1, .goal_tier = -1, .sine = -1, .awr_age = 1, .awr_wt = 1,
  };
  FofPpCfg custom = ordinary;
  custom.name = "no-theory-axioms";
  custom.tha = 1u;
  custom.smt = 0u;
  g_tptp_t0 = cli_wall_now();
  double deadline = g_tptp_t0 + 8.0;
  g_tptp_raw_pre = tptp_sys_strdup(input);
  FolClause **clauses = NULL;
  u8 *goals = NULL;
  int count = 0;
  char *pre = NULL;
  const char *early = NULL;
  u64 heap_base = 0u;
  g_tptp_load = (TptpLoad){.heap_base = &heap_base};
  if (!check(g_tptp_raw_pre != NULL &&
             tptp_load_phase(g_tptp_raw_pre, 0, 1, mode, 0, 0, (FofRelevance){0}, deadline,
                             &pre, &clauses, &goals, &count, &early),
             "initial theory axiom load failed")) {
    return 1;
  }
  heap_base = HEAP_NEXT;
  int initial_count = count;
  int ok = check(strstr(pre, "fof(int_less_successor,") != NULL &&
                 (strstr(pre, "fof(int_sum_commutative,") != NULL) == (mode == 0),
                 "the phase must load its order and arithmetic axiom families");
  char *reference_pre = tptp_sys_strdup(pre);
  TptpSolveOptions options = {0};
  int r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  ok &= check(r == 1 && g_cli_prepass_proof != NULL, "ordinary TFA reference proof missing");
  char *reference = g_cli_prepass_proof != NULL ? tptp_sys_strdup(g_cli_prepass_proof) : NULL;
  u32 steps = g_fof_pp_steps;
  setenv("THVM_ATP_FOF_SAT", "1", 1);
  r = tptp_run_cfg(clauses, goals, count, &custom, deadline, deadline, options, heap_base);
  unsetenv("THVM_ATP_FOF_SAT");
  ok &= check(r == 0 && g_fof_pp_steps == 1u && g_tfa_axiom_mode == mode &&
              g_tptp_load.cur_tfa_axioms == mode && count == initial_count &&
              reference_pre != NULL && strcmp(pre, reference_pre) == 0,
              "an undecided custom theory lane must restore the phase input and mode");
  fprintf(stderr, "test restored TFA lane mode=%d\n", mode);
  r = tptp_run_cfg(clauses, goals, count, &ordinary, deadline, deadline, options, heap_base);
  ok &= check(r == 1 && g_fof_pp_steps == steps && g_cli_prepass_proof != NULL &&
              reference != NULL && strcmp(g_cli_prepass_proof, reference) == 0,
              "the later ordinary TFA lane must reproduce its original proof");
  if (ok) {
    printf("ordinary TFA lane restored mode=%d clauses=%d steps=%u\n", mode, count, steps);
    if (print_proof) {
      fputs(g_cli_prepass_proof, stdout);
    }
  }
  tptp_sys_free(reference);
  tptp_sys_free(reference_pre);
  tptp_sys_free(g_tptp_raw_pre);
  g_tptp_raw_pre = NULL;
  vpp_declare(pc_intern("declared"), 0u);
  ok &= check(g_vpp_declared != NULL && g_vpp_ndeclared > 0u, "a declared symbol is noted");
  tptp_reset();
  ok &= check(g_vpp_declared == NULL && g_vpp_declared_cap == 0u && g_te_order == NULL,
              "a reset lets go of the declared symbols, whose memory the reload frees");
  embedded_alloc_reset();
  return ok ? 0 : 1;
}

// Every slot of the portfolio names a lane the solver knows, and none asks for no time.
static int test_slot_tables(void) {
  const TptpSlots tables[] = {
    TPTP_SLOTS(TPTP_SMALL_SLOTS),    TPTP_SLOTS(TPTP_LARGE_SLOTS),     TPTP_SLOTS(TPTP_OPEN_SLOTS),
    TPTP_SLOTS(TPTP_NET_SLOTS),      TPTP_SLOTS(TPTP_CNF_SMALL_SLOTS), TPTP_SLOTS(TPTP_CNF_SLOTS),
    TPTP_SLOTS(TPTP_CNF_LARGE_SLOTS), TPTP_SLOTS(TPTP_TFA_SLOTS),      TPTP_SLOTS(TPTP_TFA_LARGE_SLOTS),
    TPTP_SLOTS(TPTP_TF0_SLOTS),      TPTP_SLOTS(TPTP_FOF_SCHEDULE),    TPTP_SLOTS(TPTP_CNF_SCHEDULE),
    TPTP_SLOTS(TPTP_EPR_SCHEDULE),   TPTP_SLOTS(TPTP_TFA_SCHEDULE),
  };
  int ok = 1;
  for (size_t t = 0u; t < sizeof tables / sizeof tables[0]; t++) {
    for (size_t i = 0u; i < tables[t].n; i++) {
      const char *lane = tables[t].v[i].lane;
      int known = strcmp(lane, "herbrand") == 0 || strcmp(lane, "linear-model") == 0 || strcmp(lane, "ueq-wm") == 0 ||
                  strcmp(lane, "ueq-tgt-fold") == 0 || tptp_lane_by_name(lane) != NULL;
      ok &= check(known && tables[t].v[i].sec > 0.0f, lane);
    }
  }
  return !ok;
}

int main(int argc, char **argv) {
  thvm_init();
  if (test_cnf_restart() != 0 || test_slot_tables() != 0 || test_lane_generator() != 0 || test_portfolio_text() != 0 ||
      test_ueq_slots() != 0 || test_fresh_reload() != 0) {
    return 1;
  }
  if (test_clausifier() != 0 || test_erd_reload() != 0 || test_updr_reload() != 0) {
    return 1;
  }
  FILE *in = fopen("tests/atp/data/tfa/lane_axioms.p", "rb");
  if (!check(in != NULL, "could not open the typed reload fixture")) {
    return 1;
  }
  char input[2048];
  size_t n = fread(input, 1u, sizeof input - 1u, in);
  int read_ok = feof(in) && !ferror(in);
  fclose(in);
  if (!check(read_ok, "could not read the typed reload fixture")) {
    return 1;
  }
  input[n] = '\0';
  int print_proof = argc == 2 && strcmp(argv[1], "--proof") == 0;
  return test_theory_axioms(input, 0, print_proof) || test_theory_axioms(input, 1, print_proof);
}
