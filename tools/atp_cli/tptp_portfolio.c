// Shared in-process TPTP portfolio. Its caller owns the abort hook, the
// input string and the returned status line and proof.
static char *g_tptp_raw_pre = NULL;
// Which records of g_tptp_raw_pre came from the problem file rather than an include, as
// tp_preprocess found them: each load from the copy restores them (tptp_load_problem).
static u8  *g_tptp_raw_in_main = NULL;
static u32  g_tptp_raw_nrec    = 0u;
static int  g_tptp_raw_has_inc = 0;
// tptp_inproc --ueq-lane=NAME: run that one step of the pure UEQ portfolio (a completion
// lane, model search, or clausal config) alone with the whole wall, to time lanes one by one.
static const char *g_tptp_ueq_lane = NULL;
// The standalone drivers can fork on the loaded problem. A library
// call has no dispatcher and stays in the calling process.
typedef struct {
  const char        *name;
  double             sec;
  const FofPpCfg    *cfg;
  const TptpUeqLane *lane;
  u32                shuffle;
} TptpSlice;

typedef struct {
  void             *arg;
  int             (*start)(void *arg);
  const TptpSlice *(*take)(void *arg, double *limit);
} TptpDispatch;

static TptpDispatch g_tptp_dispatch;
static TptpSlice   *g_tptp_slices     = NULL;
static int          g_tptp_nslices    = 0;
static int          g_tptp_slices_max = 0;

static void tptp_slice_add(const char *name, double sec, const FofPpCfg *cfg, const TptpUeqLane *lane) {
  if (g_tptp_nslices < g_tptp_slices_max) {
    g_tptp_slices[g_tptp_nslices++] = (TptpSlice){name, sec, cfg, lane, 0u};
  }
}

static char *tptp_sys_strdup(const char *s) {
  size_t n = strlen(s) + 1u;
  char *out = (char *)malloc(n);
  if (out != NULL) {
    memcpy(out, s, n);
  }
  return out;
}

static void tptp_sys_free(void *p) {
  free(p);
}

static u8 *tptp_sys_memdup(const u8 *s, size_t n) {
  u8 *out = (u8 *)malloc(n);
  if (out != NULL) {
    memcpy(out, s, n);
  }
  return out;
}

static void tptp_reset(void) {
  fof_sine_cache_invalidate();
  fmb_free_all();
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
  i10_reset();
  fol_arith_reset();
  g_fof_arith_attach = NULL;
  g_i10_tff = 0;
#ifdef THVM_TPTP_EMBEDDED
  g_i10_alloc_tick = 0;
#endif
  g_tfa_axiom_mode = 0;
  g_tff_sort_guards = 0;
  g_fof_nm_override = -1;
  g_fof_cnf_override = -1;
  g_fof_erd_off = 0u;
  g_fof_n_erd = 0;
  g_fof_updr_off = 0u;
  g_thf_comprehension = 0;
  g_thf_partial = 0;
  g_thf_abstractions = 0;
  g_thf_has_ho_var = 0;
  tff_native_reset();
  tv_reset();
  g_te_out = (TpBuf){0};
  g_tff_proof_out = (TpBuf){0};
  g_th_out = (TpBuf){0};
  g_th_head = (TpBuf){0};
  g_th_note_rec = g_th_note_src = NULL;
  g_th_nnote = 0;
  g_th_note_cap = 0;

  pc_sym_reset();
  pc_sym = NULL;
  pc_sym_cap = 0;
  pc_sym_limit = PC_MAX_SYMS;
  pc_toks = NULL;
  pc_toks_cap = 0;
  pc_vname = NULL;
  pc_vname_cap = 0;
  pc_scope_id = pc_free_id = NULL;
  pc_scope_cap = pc_free_cap = 0;
  pc_fv_stk = NULL;
  pc_fv_cap = 0;
  pc_mv_stk = NULL;
  pc_mv_cap = 0;

  g_prov_intro = NULL;
  g_prov_nintro = 0;
  g_prov_lift = NULL;
  g_prov_rec = NULL;
  g_prov_nrec = g_prov_rec_cap = 0;
  g_prov_cnf = NULL;
  g_prov_ncnf = 0;
  g_prov_leaf = NULL;
  g_prov_nleaf = 0;
  g_prov_funnel = NULL;
  g_prov_nfunnel = 0;
  g_prov_unf = NULL;
  g_prov_nunf = g_prov_unf_cap = 0;
  g_prov_def = NULL;
  g_prov_ndef = g_prov_def_cap = 0;
  g_prov_eqg = NULL;
  g_prov_neqg = g_prov_eqg_cap = 0;
  g_prov_split = NULL;
  g_prov_nsplit = g_prov_split_cap = 0;
  g_prov_ser_fail = 0;
  g_prov_ser = NULL;
  g_prov_ser_cap = 0u;
  g_prov_tser = NULL;
  g_prov_tser_cap = 0u;
  g_prov_trivial_cnf = -1;
  g_prov_newsym_seen = NULL;
  g_prov_newsym_cap = 0;
  g_oe_form = NULL;
  g_oe_nmdef = NULL;
  g_oe_nform = g_oe_cap = 0;
  g_fof_updr = (FofUpdr){0};
  g_fof_pd = (FofPd){0};
  g_oe_key = NULL;
  g_oe_val = NULL;
  g_oe_nvar = 0;
  g_curry_fn = NULL;
  g_curry_ar = NULL;
  g_curry_nfn = g_curry_dropped = 0;
  g_cli_equals_applied = 0;
  g_cli_defunfold_n = 0;
  g_cli_sine_applied = 0;
  g_cli_goal_existential = 0;
  g_fof_soft_oversize = g_fof_ser_overflow = g_fof_dropped_n = 0;
  g_fof_or_used = g_fof_eq_used = g_fof_not_used = g_fof_or_ncl = 0;
  g_fof_wall_hit = 0;
  g_cur_prov_kind = PROV_NONE;
  g_cur_prov_ix = 0;
  g_fof_claim_why = "the front end has not run";
  g_tp_ren = NULL;
  g_tp_nren = g_tp_ren_cap = 0;
  g_tp_rec_in_main = NULL;
  g_tp_nrec_main = 0u;
  g_tp_has_inc = 0;
  g_cli_prepass_proof = NULL;
  g_cli_fof_conjecture = g_cli_fof_trivial = g_cli_fof_satref = 0;
  g_cli_tfa = g_cli_tf1 = g_cli_thf = 0;
  g_cli_thf_trivial_sat = 0;
  g_cli_tfa_trivial_sat = 0;
  g_cli_relevance_ranked = 0;
  g_cli_relevance_pruned = 0;
  strcpy(g_fof_true_name, "true");
  strcpy(g_fof_false_name, "false");
  strcpy(g_fof_ifeq_name, "ifeq");
  strcpy(g_fof_or_name, "or");
  strcpy(g_fof_eq_name, "eq");
  strcpy(g_fof_not_name, "not");
  strcpy(g_fof_sk_prefix, "sk");
  strcpy(g_fof_def_prefix, "def");
  g_cli_work_depth = 0;
  g_cli_work_excl = g_cli_work_pause0 = 0.0;

  fol_set_poll(NULL);
  g_embedded_cnf_abort = NULL;
  cnf_set_work_deadline(0.0);
  cnf_set_wall_deadline(0.0);
  fol_set_label_floor(0x10000u);
  fol_reset_skolem();
  fol_reset_tseitin();
  thvm_lpo_set_persist(0u);
  thvm_lpo_invalidate();
  thvm_kbo_set_persist(0u);
  thvm_kbo_invalidate();
  thvm_atp_set_twee_weights(-1, -1, -1);
}

typedef struct {
  u8 *in_main;
  u32 nrec;
  int has_inc;
  int pruned;
} TptpUeqSource;

typedef struct {
  FofRelevance relevance;
  int fsr;
  int sos;
  const FofOrder *order;
  int strategy;
  int select;
  int avatar;
  u8  sac;
  u8  tgt;
  u8  unfold_defs;
  u8  lrs;
  u8  discount_override;  // 0 default, 1 Otter, 2 Discount
  u8  bsr;
  u8  urr;                // URR: 0 off, 1 ec_only, 2 full, 3 on
  u8  der;                // 1 destructive equality resolution
  u8  cond;               // 1 clause condensation
  u8  bce;                // 1 blocked clause elimination
  u8  no_br;              // 1 disable binary resolution
  u8  rev_pol;            // 1 reverse polarity in literal selection
  u8  kws;                // KBO weight scheme (0..4)
  u8  age_depth;          // 1 derivation-depth age queue
  u8  fd_mode;            // forward demodulation: 0 all, 1 preordered, 2 off
  u8  bd_mode;            // backward demodulation: 0 all, 1 preordered, 2 off
  u8  fgj;                // 1 forward ground joinability redundancy check
  u8  emit_saturation;
  u8  thf_comp;           // 1 enable THF comprehension constants
  u8  classic_order;      // 1 use the engine's own order in this phase
  u8  tfa_axioms;         // TFA theory axioms: 0 all, 1 order only, 2 none
  u8  tff_guards;         // TF0 nonmonotonic sort encoding: 0 tags, 1 guard predicates, 2 native
  u8  goal_tier_mode;     // 0 engine default, 1 off, 2 on
  u32 s2a;                // sine_to_age coefficient (0 = off)
  u32 slsq;               // sine_level_split_queue cutoff (0 = off)
  u32 nwc10;              // non-goal weight coefficient x10 (0 = default)
  u32 awr_age;
  u32 awr_wt;
  int naming_threshold;   // -1 default (8), 0 off (legacy), 1..62 PG threshold
  const TptpCompletionOptions *completion;
  const TptpUeqSource *expanded_ueq;  // borrowed record origins of the scheduler's expanded text
} TptpSolveOptions;

enum {
  TPTP_STRATEGY_DEFAULT,
  TPTP_STRATEGY_RESOLUTION,
  TPTP_STRATEGY_GOAL_PREDICATES,
  TPTP_STRATEGY_SUPERPOSITION,
  TPTP_STRATEGY_FINITE_MODEL,
};

// THVM_TPTP_TRACE: one stderr line per lane (start, end, setup time, steps, result).
static int    g_tptp_trace = 0;
static char   g_tptp_winner[64];
static double g_tptp_t0    = 0.0;

// The clausal lanes that run Vampire's passive container and generation
// order (FofPpCfg.vorder, fof_lane_vampire_order): each answers more of the
// core lists' problems with them than without at 15 s, in paired reruns.
static const char *const TPTP_VORDER_LANES[] = {
  "epr-lpo", "sup-lpo-sos", "sup-sine-rev", "sup-sine-rev-sos", "sup-sine-tgt", "vamp-lpo",
  "vamp-lpo-av", "vamp-lpo-n10", "vamp-lpo-sac-vo", "vamp-lrg", "vamp-n10", "vamp-pre0", "vamp-rev",
  "vamp-s-n10", "vamp-s-n10w", "vamp-sos", "vamp-sos-sac", "vamp-sx-s10", "vamp-sx-sos",
  "vamp-sx-sossac", "vamp-sx-thf", "vamp-urr", "vamp-urr1", "vamp-urr2", "vamp-x-tgt",
  "vamp-x-tgt-net", "vamp-x-urrs2a",
};

static u8 tptp_lane_vorder(const char *name) {
  size_t n = sizeof TPTP_VORDER_LANES / sizeof TPTP_VORDER_LANES[0];
  for (size_t i = 0; name != NULL && i < n; i++) {
    if (strcmp(TPTP_VORDER_LANES[i], name) == 0) {
      return 1u;
    }
  }
  return 0u;
}

typedef struct {
  u8 erd_off;
  u8 updr_off;
  u8 whole;     // clauses of up to FOL_MAX_LITS literals stay whole
} TptpInputPasses;

// The loaded problem and the load phase's settings. A lane can
// temporarily load the input under its own settings.
typedef struct {
  FolClause  ***clauses;
  u8          **goals;
  int          *count;
  char        **pre;
  u64          *heap_base;
  int           is_tff, is_tfa, tfa_axioms, tff_guards;
  FofRelevance  relevance;
  int           nm, cnf;           // the phase's naming threshold and clausifier
  int           cur_nm, cur_cnf, cur_tfa_axioms;
  TptpInputPasses passes;
  u8            on;
  u8            wide;             // the input has a clause of more than FOL_WIDE_LITS literals
  u8            unit_input;
  u8            thf_projection;
  u8            model_attempted;
} TptpLoad;
static TptpLoad g_tptp_load;

static int tptp_lane_load(int nm, int cnf, int tfa_axioms, TptpInputPasses passes,
                          double load_end, double deadline);

// The clausifier and naming threshold lane c runs under.
static void tptp_lane_want(const FofPpCfg *c, int *nm, int *cnf) {
  if (c != NULL && c->cnf != 0u) {
    *cnf = (int)c->cnf - 1;
    *nm = c->nm;
  }
}

static int tptp_lane_tfa_axioms(const FofPpCfg *lane, int is_tfa, int phase_mode) {
  if (is_tfa && lane != NULL && lane->vorder == FOF_VORDER_INPUT) {
    return lane->tha == 0u ? TFA_AS_WRITTEN : lane->tha == 1u ? TFA_AS_WRITTEN_NONE : TFA_AS_WRITTEN_SOME;
  }
  if (!is_tfa || lane == NULL || lane->tha == 0u) {
    return phase_mode;
  }
  return lane->tha == 1u ? 2 : 1;
}

static int tptp_run_loaded(FolClause **clauses, const u8 *goals, int count,
                           const FofPpCfg *base, double lane_end, double deadline,
                           TptpSolveOptions options, u64 heap_base);

static u8 tptp_loaded_whole(void) {
  return g_fol_wide_cut > FOL_WIDE_LITS;
}

// The phase's input again, where a lane left another load.
static void tptp_phase_load(double deadline) {
  const TptpLoad *L = &g_tptp_load;
  if (!L->on) {
    return;
  }
  int nm = (int)fof_naming_threshold_of(L->nm), cnf = fof_cnf_mode_of(L->cnf);
  if (nm != L->cur_nm || cnf != L->cur_cnf || L->tfa_axioms != L->cur_tfa_axioms ||
      L->passes.erd_off != g_fof_erd_off || L->passes.updr_off != g_fof_updr_off ||
      (L->wide && L->passes.whole != tptp_loaded_whole())) {
    tptp_lane_load(nm, cnf, L->tfa_axioms, L->passes, deadline, deadline);
  }
}

// A slot of a fitted table counts its lane's search. Making the lane's clauses
// of a large input can take as long as the slot, so that has up to this many
// seconds of its own, and loading the problem again for the lane is not
// counted. The next slot takes the load as it is.
static double g_tptp_slot_setup = 0.0;

static int tptp_run_cfg(FolClause **clauses, const u8 *goals, int count,
                        const FofPpCfg *base, double lane_end, double deadline,
                        TptpSolveOptions options, u64 heap_base) {
  if ((base->erd_off && base->vpp.erd) || (base->updr_off && base->vpp.updr)) {
    return 0;
  }
  // A universal unit equality is unchanged by naming, clausification,
  // pure-predicate elimination and equality resolution with deletion.
  if (g_tptp_load.unit_input) {
    return tptp_run_loaded(clauses, goals, count, base, lane_end, deadline, options, heap_base);
  }
  // A lane that follows Vampire makes its own clauses of the formulas
  // (fof_lane.c), and a clause reads the same under every clausifier.
  int own = fof_lane_clausifies(base, count);
  int as_loaded = own || !fof_vpp_formulas(count);
  // A lane that resolves X != t at Vampire's place, after it unfolds the
  // definitions, needs the clauses before the load's own pass.
  u8 late_erd = base->vpp.erd && (g_fof_erd_off || (g_fof_n_erd > 0 && g_tptp_load.on));
  TptpInputPasses passes = {base->erd_off || late_erd, base->updr_off, tptp_loaded_whole()};
  if (own) {
    passes = (TptpInputPasses){g_fof_erd_off, g_fof_updr_off, tptp_loaded_whole()};
  } else if (g_tptp_load.on && g_tptp_load.wide) {
    passes.whole = base->max_lits > FOL_WIDE_LITS;
  }
  int reload_passes = passes.erd_off != g_fof_erd_off || passes.updr_off != g_fof_updr_off ||
                      passes.whole != tptp_loaded_whole();
  if (!g_tptp_load.on) {
    if (reload_passes) {
      return 0;
    }
    if (base->cnf != 0u && !as_loaded &&
        ((int)base->cnf - 1 != fof_cnf_mode() ||
         fof_naming_threshold_of(base->nm) != fof_naming_threshold())) {
      return 0;
    }
    if (tptp_lane_tfa_axioms(base, g_cli_tfa, g_tfa_axiom_mode) != g_tfa_axiom_mode) {
      return 0;
    }
    return tptp_run_loaded(clauses, goals, count, base, lane_end, deadline, options, heap_base);
  }
  int nm = g_tptp_load.nm, cnf = g_tptp_load.cnf;
  tptp_lane_want(base, &nm, &cnf);
  nm = as_loaded ? g_tptp_load.cur_nm : (int)fof_naming_threshold_of(nm);
  cnf = as_loaded ? g_tptp_load.cur_cnf : fof_cnf_mode_of(cnf);
  int tfa_axioms = tptp_lane_tfa_axioms(base, g_tptp_load.is_tfa, g_tptp_load.tfa_axioms);
  int in_slot = g_tptp_slot_setup > 0.0;
  double now = cli_wall_now();
  int changed = nm != g_tptp_load.cur_nm || cnf != g_tptp_load.cur_cnf ||
                tfa_axioms != g_tptp_load.cur_tfa_axioms || reload_passes;
  double load_end = fmin(in_slot ? lane_end + 0.05 * (deadline - now) : lane_end, deadline);
  if (changed && (load_end <= now || embedded_abort_requested() ||
                  !tptp_lane_load(nm, cnf, tfa_axioms, passes, load_end, deadline))) {
    return 0;
  }
  if (changed && in_slot) {
    lane_end += cli_wall_now() - now;
  }
  int r = tptp_run_loaded(*g_tptp_load.clauses, *g_tptp_load.goals, *g_tptp_load.count, base,
                          lane_end, deadline, options, *g_tptp_load.heap_base);
  if (changed && r == 0 && !in_slot) {
    tptp_phase_load(deadline);
  }
  return r;
}

// Whether a lane that infers only with the goal's clauses has none of them. It
// would file all the axioms, which takes a second for 20000 clauses, and stop.
static int tptp_unsupported(const FofPpCfg *cfg, const u8 *goals, int count) {
  if (cfg->gtg != 0u || (cfg->sos != FOF_SOS_ACTIVE_AXIOMS && cfg->sos != FOF_SOS_ACTIVE_ALL)) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    if (goals[i]) {
      return 0;
    }
  }
  return 1;
}

static int tptp_run_loaded(FolClause **clauses, const u8 *goals, int count,
                           const FofPpCfg *base, double lane_end, double deadline,
                           TptpSolveOptions options, u64 heap_base) {
  if (lane_end > deadline) {
    lane_end = deadline;
  }
  double now = cli_wall_now();
  if (lane_end <= now || embedded_abort_requested() || tptp_unsupported(base, goals, count)) {
    return 0;
  }
  g_fof_pp_search_sec = 0.0;
  if (g_tptp_slot_setup > 0.0) {
    g_fof_pp_search_sec = lane_end - now;
    lane_end            = fmin(deadline, lane_end + g_tptp_slot_setup);
  }
  g_fof_pp_setup_sec = 0.0;
  g_fof_pp_steps     = 0u;
  FofPpCfg cfg = *base;
  cfg.share = 1.0;
  if (options.classic_order) {
    cfg.vorder = 0u;
  } else if (cfg.vorder == 0u) {
    cfg.vorder = tptp_lane_vorder(cfg.name);
  }
  cfg.emit_saturation = options.emit_saturation && g_tptp_load.unit_input;
  if (options.fsr != 0) {
    cfg.fsr = options.fsr;
  }
  if (options.sos != 0) {
    cfg.sos = options.sos;
  }
  fof_apply_order(&cfg, options.order);
  g_cli_main_t0 = now;
  g_cli_wall_sec = lane_end - now;
  jmp_buf *saved_giveup = g_tp_giveup_trap;
  jmp_buf *saved_exhaust = thvm_heap_exhaust_jmp;
  double saved_fe = g_cli_fe_deadline;
  g_cli_fe_deadline = lane_end;
  FolLoss lost = g_fol_loss;
  u32 saved_lit_limit = g_fol_lit_limit, saved_wide_cut = g_fol_wide_cut;
  g_fol_wide_cut = g_fol_lit_limit = cfg.max_lits == 0u ? FOL_WIDE_LITS : cfg.max_lits;
  jmp_buf lane_jb;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &lane_jb;
  thvm_heap_exhausted = 0;
  // One LPO comparison of large terms can outlast the lane (ueq-lpo-arity ran 25 s on a 1 s
  // wall on LAT080-1), and the saturation loop polls only between comparisons: the comparator
  // stops at the lane's end too.
  thvm_atp_arm_lpo_wall(lane_end - now);
  int result = 0;
  int nsyms = pc_nsyms;
  if (setjmp(lane_jb) == 0) {
    result = fof_clausal_prepass(clauses, goals, count, &cfg);
  } else {
    g_cli_prepass_proof = NULL;
    result = 0;
  }
  thvm_atp_arm_lpo_wall(0.0);
  g_fof_pp_search_sec = 0.0;
  thvm_heap_exhausted = 0;
  g_embedded_oom = 0;
  g_tp_giveup_trap = saved_giveup;
  thvm_heap_exhaust_jmp = saved_exhaust;
  g_cli_fe_deadline = saved_fe;
  fol_set_poll(NULL);
  cnf_set_wall_deadline(0.0);
  HEAP_NEXT = heap_base;
  thvm_kbo_invalidate();
  thvm_lpo_invalidate();
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f setup %.3f steps %u r=%d\n", cfg.name,
            now - g_tptp_t0, cli_wall_now() - g_tptp_t0, g_fof_pp_setup_sec, g_fof_pp_steps, result);
    if (g_lemma_log != NULL) {
      fprintf(stderr, "tptp lane %-20s shared out %u in %u given %u sec %.3f\n", cfg.name,
              g_lemma_n_out, g_lemma_n_in, g_lemma_n_given, g_lemma_sec);
    }
    static const char *const why[FOL_LOST_NWHY] = {
      "lits", "vars", "alloc", "depth", "vtree", "vgen", "redundancy", "sort"
    };
    for (u32 k = 0; k < FOL_LOST_NWHY; k++) {
      u64 delta = g_fol_loss.by_reason[k] - lost.by_reason[k];
      if (delta != 0u) {
        fprintf(stderr, "tptp lane %-20s lost %s %llu\n", cfg.name, why[k],
                (unsigned long long)delta);
      }
    }
  }
  g_fol_loss = lost;
  g_fol_lit_limit = saved_lit_limit;
  g_fol_wide_cut = saved_wide_cut;
  if ((result == 1 && g_cli_prepass_proof != NULL) || result == 2) {
    snprintf(g_tptp_winner, sizeof g_tptp_winner, "%s", cfg.name);
    return result;
  }
  // Vampire runs each strategy in a fresh process: the next lane numbers
  // its introduced symbols (sF<n>, sP<n>) from scratch, so a precedence
  // that breaks ties by label orders them as the lane would alone.
  pc_sym_truncate(nsyms);
  return 0;
}

static int tptp_run_cfg_list(FolClause **clauses, const u8 *goals, int count,
                             const FofPpCfg *list, size_t n, double budget,
                             double deadline, TptpSolveOptions options, u64 heap_base) {
  double now = cli_wall_now();
  double rem = deadline - now;
  if (rem <= 0.0 || budget <= 0.0 || embedded_abort_requested()) {
    return 0;
  }
  if (budget > rem) {
    budget = rem;
  }
  double total_share = 0.0;
  for (size_t i = 0; i < n; i++) {
    total_share += list[i].share > 0.0 ? list[i].share : 1.0;
  }
  double end_all = now + budget;
  for (size_t i = 0; i < n; i++) {
    double cur = cli_wall_now();
    if (cur >= end_all || cur >= deadline || embedded_abort_requested()) {
      break;
    }
    double sh = list[i].share > 0.0 ? list[i].share : 1.0;
    double step = budget * (sh / total_share);
    double lane_end = (i + 1u == n) ? end_all : fmin(end_all, cur + step);
    int r = tptp_run_cfg(clauses, goals, count, &list[i], lane_end, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  return 0;
}

static int tptp_run_fmb_slice_ex(FolClause **clauses, int count, const char *pre,
                                 int is_typed, double slice_end, double deadline,
                                 u64 heap_base, int keep_on_wall, FmbOptions opts) {
  if (fmb_input_refused()) {
    return 0;
  }
  if (slice_end > deadline) {
    slice_end = deadline;
  }
  if (slice_end <= cli_wall_now() || embedded_abort_requested()) {
    return 0;
  }
  double saved_fe = g_cli_fe_deadline;
  g_cli_fe_deadline = slice_end;
  g_fmb_typed = is_typed;
  double now = cli_wall_now();
  int claimed = fmb_run_ex(clauses, count, pre, keep_on_wall, opts);
  g_cli_fe_deadline = saved_fe;
  HEAP_NEXT = heap_base;
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", opts.probe ? "fmb-small" : "fmb",
            now - g_tptp_t0, cli_wall_now() - g_tptp_t0, claimed);
  }
  return claimed;
}

static int tptp_run_fmb_slice(FolClause **clauses, int count, const char *pre,
                              int is_typed, double slice_end, double deadline,
                              u64 heap_base) {
  return tptp_run_fmb_slice_ex(clauses, count, pre, is_typed, slice_end, deadline, heap_base,
                                  0, (FmbOptions){.start_n = 1u});
}

typedef struct {
  u32 start_n;
  u32 cnf;
  int nm;
  u8  function, group;   // Vampire's fmbas
  u8  binary_cells;
  u8  ratio10;
  u8  erd_off;
  u8  updr_off;
} TptpFmbLane;

static int tptp_fmb_number(const char *p, const char *end, u32 max, u32 *out) {
  if (p == end) {
    return 0;
  }
  u32 n = 0u;
  for (; p < end; p++) {
    if (*p < '0' || *p > '9') {
      return 0;
    }
    u32 digit = (u32)(*p - '0');
    if (digit > max || n > (max - digit) / 10u) {
      return 0;
    }
    n = 10u * n + digit;
  }
  *out = n;
  return 1;
}

// Return 1 for an isolated model lane, 0 for other lanes, -1 on malformed options.
static int tptp_fmb_parse(const char *lane, TptpFmbLane *cfg) {
  *cfg = (TptpFmbLane){.nm = -1};
  if (lane == NULL || strncmp(lane, "fmb", 3) != 0 || (lane[3] && lane[3] != ':')) {
    return 0;
  }
  const char *p = lane + 3;
  while (*p) {
    p++;
    const char *end = p + strcspn(p, ",");
    if (strncmp(p, "ss=", 3) == 0) {
      if (cfg->start_n || !tptp_fmb_number(p + 3, end, FMB_MAX_N, &cfg->start_n) || !cfg->start_n) {
        return -1;
      }
    } else if (strncmp(p, "sr=", 3) == 0 && !cfg->ratio10) {
      size_t len = (size_t)(end - p);
      if ((len != 4u && len != 6u) || p[3] < '0' || p[3] > '4' ||
          (len == 6u && (p[4] != '.' || p[5] < '0' || p[5] > '9'))) {
        return -1;
      }
      cfg->ratio10 = (u8)(10 * (p[3] - '0') + (len == 6u ? p[5] - '0' : 0));
      if (!cfg->ratio10 || cfg->ratio10 > 40u) {
        return -1;
      }
    } else if (strncmp(p, "cnf=", 4) == 0) {
      if (cfg->cnf || !tptp_fmb_number(p + 4, end, 1 + FOF_CNF_NEWCNF, &cfg->cnf) || !cfg->cnf) {
        return -1;
      }
    } else if (strncmp(p, "nm=", 3) == 0) {
      u32 n;
      if (cfg->nm >= 0 || !tptp_fmb_number(p + 3, end, 32767u, &n) || n == 1u) {
        return -1;
      }
      cfg->nm = (int)n;
    } else if ((size_t)(end - p) == sizeof("as=function") - 1u &&
               !memcmp(p, "as=function", sizeof("as=function") - 1u) && !cfg->function && !cfg->group) {
      cfg->function = 1u;
    } else if (end - p == 8 && !memcmp(p, "as=group", 8) && !cfg->function && !cfg->group) {
      cfg->group = 1u;
    } else if ((size_t)(end - p) == sizeof("cells=all") - 1u &&
               !memcmp(p, "cells=all", sizeof("cells=all") - 1u) && !cfg->binary_cells) {
      cfg->binary_cells = 1u;
    } else if (end - p == 7 && !memcmp(p, "erd=off", 7) && !cfg->erd_off) {
      cfg->erd_off = 1u;
    } else if (end - p == 8 && !memcmp(p, "updr=off", 8) && !cfg->updr_off) {
      cfg->updr_off = 1u;
    } else {
      return -1;
    }
    p = end;
  }
  if (!cfg->start_n) {
    cfg->start_n = 1u;
  }
  return 1;
}

// ms_only: the multi-sorted search alone (fmb_resume_ms), the builder kept
// for a later slice.
typedef enum { TPTP_FMB_FINAL, TPTP_FMB_SORTS, TPTP_FMB_MAIN } TptpFmbSlot;

static int tptp_resume_fmb_slice_ex(const char *pre, int is_typed, double slice_end,
                                    double deadline, u64 heap_base, TptpFmbSlot slot) {
  if (!g_fmb.resumable) {
    return 0;
  }
  if (slice_end > deadline) {
    slice_end = deadline;
  }
  if (slice_end <= cli_wall_now() || embedded_abort_requested()) {
    return 0;
  }
  double saved_fe = g_cli_fe_deadline;
  g_cli_fe_deadline = slice_end;
  g_fmb_typed = is_typed;
  double now = cli_wall_now();
  int claimed = slot == TPTP_FMB_SORTS ? fmb_resume_ms(pre) : fmb_resume(pre, slot == TPTP_FMB_MAIN);
  g_cli_fe_deadline = saved_fe;
  HEAP_NEXT = heap_base;
  if (g_tptp_trace) {
    const char *name = slot == TPTP_FMB_SORTS ? "fmb-ms" : slot == TPTP_FMB_MAIN ? "fmb" : "fmb-resume";
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", name,
            now - g_tptp_t0, cli_wall_now() - g_tptp_t0, claimed);
  }
  return claimed;
}

static int tptp_resume_fmb_slice(const char *pre, int is_typed, double slice_end,
                                 double deadline, u64 heap_base) {
  return tptp_resume_fmb_slice_ex(pre, is_typed, slice_end, deadline, heap_base, TPTP_FMB_FINAL);
}

// One slot of the typed model search. A paused grounding resumes. One the
// wall cut short starts again, and an exhausted search stays closed. The
// last slot releases the builder before the portfolio reloads the input.
typedef enum { TF0_MODELS_FIRST, TF0_MODELS_NEXT, TF0_MODELS_LAST } Tf0ModelSlot;
static int tptp_tf0_models(FolClause **clauses, int count, const char *pre, Tf0ModelSlot slot,
                           double slice_end, double deadline, u64 heap_base) {
  int claimed = 0;
  int keep = slot != TF0_MODELS_LAST;
  if (slot != TF0_MODELS_FIRST && g_fmb.resumable) {
    claimed = tptp_resume_fmb_slice_ex(pre, 1, slice_end, deadline, heap_base,
                                       keep ? TPTP_FMB_MAIN : TPTP_FMB_FINAL);
  } else if (slot == TF0_MODELS_FIRST || g_fmb_wall_stopped) {
    claimed = tptp_run_fmb_slice_ex(clauses, count, pre, 1, slice_end, deadline, heap_base,
                                    keep, (FmbOptions){.start_n = 1u});
  }
  if (claimed) {
    strcpy(g_tptp_winner, "fmb");
  }
  return claimed;
}

static const char *tptp_status_from_r(int r) {
  if (r == 1) {
    return g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
  }
  if (r == 2) {
    return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
  }
  return NULL;
}

static void tptp_restore_records(const u8 *in_main, u32 nrec, int has_inc) {
  g_tp_has_inc = has_inc;
  g_tp_nrec_main = nrec;
  g_tp_rec_in_main = NULL;
  if (nrec > 0u) {
    g_tp_rec_in_main = embedded_malloc(nrec);
    if (g_tp_rec_in_main == NULL) {
      tp_giveup("out of memory reloading include flags");
    }
    memcpy(g_tp_rec_in_main, in_main, nrec);
  }
}

static void tptp_reload_start(const char *raw_pre, double deadline) {
  tptp_reset();
  embedded_alloc_reset();
  lemma_share_drop();
  g_embedded_active = 1;
  HEAP_NEXT = 1;
  g_cli_want_proof = g_prov_on = g_tp_ren_on = 1;
  if (raw_pre == g_tptp_raw_pre) {
    tptp_restore_records(g_tptp_raw_in_main, g_tptp_raw_nrec, g_tptp_raw_has_inc);
  }
  g_cli_fe_deadline = deadline;
  g_embedded_cnf_abort = embedded_abort_requested;
}

enum { THF_OPEN_CLAUSES = 1000 };

// thf_comp: bit 0 adds the THF comprehension constants, bit 1 the
// higher-order Skolem functions and partial applications, bit 2 the
// abstractions of the conjecture's formulas, bit 3 a first-order
// projection for refutation only (thf_encode.c).
static int tptp_load_problem(const char *raw_pre, int is_thf, int is_tff,
                             int tfa_axioms, int tff_guards, int thf_comp,
                             int nm_override, int cnf_override, TptpInputPasses passes, FofRelevance relevance,
                             double deadline, char **pre_out, FolClause ***clauses_out,
                             u8 **goals_out, int *count_out, const char **early_out) {
  tptp_reload_start(raw_pre, deadline);
  g_tfa_axiom_mode = tfa_axioms;
  g_tff_sort_guards = tff_guards;
  g_thf_comprehension = thf_comp & 1;
  g_thf_partial = (thf_comp >> 1) & 1;
  g_thf_abstractions = (thf_comp >> 2) & 1;
  g_fof_nm_override = nm_override;
  g_fof_cnf_override = cnf_override;
  g_fof_erd_off = passes.erd_off;
  g_fof_updr_off = passes.updr_off;
  g_fol_wide_cut = g_fol_lit_limit = passes.whole ? FOL_MAX_LITS : FOL_WIDE_LITS;
  g_fol_wide_clauses = 0u;
  *early_out = NULL;
  char *pre = embedded_strdup(raw_pre);
  if (pre == NULL) {
    *early_out = "ResourceOut";
    return 0;
  }
  if (is_thf) {
    g_tp_has_inc = 0;
    pre = thf_encode_mode(pre, (thf_comp >> 3) & 1);
    if (g_cli_thf_trivial_sat) {
      embedded_free(pre);
      *early_out = "Satisfiable";
      return 0;
    }
  } else if (is_tff) {
    g_tp_has_inc = 0;
    pre = tff_erase_relevance(pre, relevance);
    if (g_cli_tfa_trivial_sat) {
      embedded_free(pre);
      *early_out = g_cli_tfa_trivial_sat == 2 ? "CounterSatisfiable" : "Satisfiable";
      return 0;
    }
    if (g_cli_relevance_ranked && *pre == '\0') {
      embedded_free(pre);
      *early_out = "GaveUp";
      return 0;
    }
  }
  cli_fe_check("TPTP translation");
  if (g_cli_prepass_proof != NULL) {
    embedded_free(pre);
    *early_out = "Theorem";
    return 0;
  }
  pre = tp_unquote_names(pre);
  tp_shorten_names(pre);
  tp_fof_load_raw(NULL, pre, clauses_out, goals_out, count_out);
  if (g_fmb_positive_sat) {
    embedded_free(pre);
    *early_out = "Satisfiable";
    return 0;
  }
  if (g_cli_fof_trivial) {
    embedded_free(pre);
    *early_out = g_cli_prepass_proof != NULL
                   ? (g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable")
                   : "GaveUp";
    return 0;
  }
  *pre_out = pre;
  return 1;
}

// The lanes' problem: tptp_solve's variables, loaded by a phase with these options.
static void tptp_load_note(FolClause ***clauses, u8 **goals, int *count, char **pre, int is_thf,
                           int is_tff, int tfa_axioms, int tff_guards, int nm, int cnf,
                           FofRelevance relevance) {
  TptpLoad *L = &g_tptp_load;
  u64 *heap_base = L->heap_base;
  *L = (TptpLoad){
    .clauses = clauses, .goals = goals, .count = count, .pre = pre, .heap_base = heap_base,
    .is_tff = is_tff, .is_tfa = g_cli_tfa, .tfa_axioms = tfa_axioms, .tff_guards = tff_guards,
    .relevance = relevance, .nm = nm, .cnf = cnf,
    .cur_nm = (int)fof_naming_threshold_of(nm), .cur_cnf = fof_cnf_mode_of(cnf),
    .cur_tfa_axioms = g_tfa_axiom_mode, .passes = {g_fof_erd_off, g_fof_updr_off, tptp_loaded_whole()},
    .wide = g_fol_wide_clauses != 0u,
    .on = !is_thf && g_tptp_raw_pre != NULL && heap_base != NULL,
  };
}

static int tptp_load_phase_nm(const char *raw_pre, int is_thf, int is_tff,
                              int tfa_axioms, int tff_guards, int thf_comp,
                              int nm_override, FofRelevance relevance, double deadline,
                              char **pre_out, FolClause ***clauses_out,
                              u8 **goals_out, int *count_out, const char **early_out) {
  int ok = tptp_load_problem(raw_pre, is_thf, is_tff, tfa_axioms, tff_guards, thf_comp,
                             nm_override, -1, (TptpInputPasses){0}, relevance, deadline, pre_out, clauses_out,
                             goals_out, count_out, early_out);
  tptp_load_note(clauses_out, goals_out, count_out, pre_out, is_thf, is_tff, tfa_axioms,
                 tff_guards, nm_override, -1, relevance);
  g_tptp_load.on &= (u8)(ok && raw_pre == g_tptp_raw_pre);
  if (g_tptp_trace && is_thf) {
    fprintf(stderr, "tptp load thf_comp=%d, %d clause(s)\n", thf_comp, ok ? *count_out : 0);
  }
  return ok;
}

// One load under the lane settings, its give-ups and heap exhaustion caught.
static int tptp_lane_try(const TptpLoad *L, int nm, int cnf, int tfa_axioms,
                         TptpInputPasses passes, double deadline, char **pre, const char **early) {
  jmp_buf *saved_giveup = g_tp_giveup_trap;
  jmp_buf *saved_exhaust = thvm_heap_exhaust_jmp;
  jmp_buf jb;
  volatile int ok = 0;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted = 0;
  if (setjmp(jb) == 0) {
    ok = tptp_load_problem(g_tptp_raw_pre, L->thf_projection, L->is_tff, tfa_axioms, L->tff_guards,
                           L->thf_projection ? 8 : 0, nm, cnf, passes, L->relevance, deadline, pre,
                           L->clauses, L->goals, L->count, early);
  }
  g_tp_giveup_trap = saved_giveup;
  thvm_heap_exhaust_jmp = saved_exhaust;
  thvm_heap_exhausted = 0;
  g_embedded_oom = 0;
  return ok;
}

// A load that fails or decides the problem restores the phase input and
// returns 0. A resumable model search starts again on the new clauses.
static int tptp_lane_load(int nm, int cnf, int tfa_axioms, TptpInputPasses passes,
                          double load_end, double deadline) {
  TptpLoad L = g_tptp_load;
  int trace_axioms = tfa_axioms != L.cur_tfa_axioms;
  int trace_erd = passes.erd_off != g_fof_erd_off;
  int trace_updr = passes.updr_off != g_fof_updr_off;
  int trace_whole = passes.whole != tptp_loaded_whole();
  int fmb_pending = g_fmb.resumable || g_fmb_wall_stopped;
  int fmb_deep = g_fmb_deep;
  double t0 = cli_wall_now();
  const char *early = NULL;
  char *pre = NULL;
  int ok = tptp_lane_try(&L, nm, cnf, tfa_axioms, passes, load_end, &pre, &early);
  if (!ok) {
    g_cli_prepass_proof = NULL;
    nm = (int)fof_naming_threshold_of(L.nm);
    cnf = fof_cnf_mode_of(L.cnf);
    tfa_axioms = L.tfa_axioms;
    if (!tptp_lane_try(&L, nm, cnf, tfa_axioms, L.passes, deadline, &pre, &early)) {
      tp_giveup("could not restore the phase input");
      return 0;
    }
  }
  *L.pre = pre;
  *L.heap_base = HEAP_NEXT;
  g_tptp_load.cur_nm = nm;
  g_tptp_load.cur_cnf = cnf;
  g_tptp_load.cur_tfa_axioms = tfa_axioms;
  g_tptp_load.wide = g_fol_wide_clauses != 0u;
  if (ok) {
    g_tptp_load.seconds = cli_wall_now() - t0;
  }
  g_fmb_wall_stopped = fmb_pending;
  g_fmb_deep = fmb_deep;
  if (g_tptp_trace) {
    fprintf(stderr, "tptp load cnf=%d nm=%d %.3f s, %d clause(s)%s\n", cnf + 1, nm,
            cli_wall_now() - t0, *L.count, ok ? "" : " (the phase's again)");
    if (trace_axioms) {
      fprintf(stderr, "tptp load tfa_axioms=%d, %d clause(s)\n", tfa_axioms, *L.count);
    }
    if (trace_erd) {
      fprintf(stderr, "tptp load erd_off=%u, %d clause(s)\n", g_fof_erd_off, *L.count);
    }
    if (trace_updr) {
      fprintf(stderr, "tptp load updr_off=%u, %d clause(s)\n", g_fof_updr_off, *L.count);
    }
    if (trace_whole) {
      fprintf(stderr, "tptp load whole=%u, %d clause(s)\n", tptp_loaded_whole(), *L.count);
    }
  }
  return ok;
}

static int tptp_load_phase(const char *raw_pre, int is_thf, int is_tff,
                           int tfa_axioms, int tff_guards, int thf_comp,
                           FofRelevance relevance, double deadline,
                           char **pre_out, FolClause ***clauses_out,
                           u8 **goals_out, int *count_out, const char **early_out) {
  return tptp_load_phase_nm(raw_pre, is_thf, is_tff, tfa_axioms, tff_guards, thf_comp,
                            -1, relevance, deadline, pre_out, clauses_out, goals_out, count_out, early_out);
}

static const AtpSineOptions TPTP_SINE_INC  = {1.2f, 3u, 20u, 1u, 0u};
static const AtpSineOptions TPTP_SINE_TGT  = {1.0f, 1u, 0u,  0u, 0u};
static const AtpSineOptions TPTP_SINE_REV  = {1.0f, 2u, 10u, 0u, 0u};
static const AtpSineOptions TPTP_SINE_NSOS = {1.5f, 2u, 0u,  0u, 0u};
static const AtpSineOptions TPTP_SINE_S2A  = {1.0f, 0u, 8u,  0u, 0u};
static const AtpSineOptions TPTP_SINE_VS   = {1.0f, 20u, 8u, 0u, 0u};

static const FofPpCfg TPTP_CFG_NEWCNF = {
  .name = "sup-newcnf", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .lrs = 1,
  .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL, .s2a = 1, .fsr = 1, .urr = 2,
  .der = 1, .no_br = 1, .age_depth = 1, .bd_mode = 1, .sos = FOF_SOS_ACTIVE_ALL,
  .unfold_defs = 1, .drc = 1, .bs_off = 1, .cnf = 1 + FOF_CNF_NEWCNF, .nm = 6,
  .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 1.0,
};

// FOF_SUP_VAMP_XTRA's vamp-x-tgt under the learned clause priority, ten selections by it
// to one by age (docs/ATP/clause_net.md).
static const FofPpCfg TPTP_CFG_NET = {
  .name = "vamp-x-tgt-net", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
  .discount = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .tgt = 1, .fsr = 1, .der = 1,
  .awr_age = 1, .awr_wt = 10, .net = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &FOF_SINE_X_SD20, .share = 1.0,
};

static const FofPpCfg TPTP_CFG_SINE_INC = {
  .name = "sup-sine-inc", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
  .discount = 1, .fsr = 1, .urr = 2, .awr_age = 1, .awr_wt = 1,
  .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &TPTP_SINE_INC, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_SINE_TGT = {
  .name = "sup-sine-tgt", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
  .discount = 0, .fsr = 1, .tgt = 1u, .age_depth = 1u, .awr_age = 1, .awr_wt = 10,
  .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &TPTP_SINE_TGT, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_UNFOLD = {
  .name = "sup-unfold", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
  .discount = 1, .sp = FOF_SP_FREQUENCY, .fsr = 0, .unfold_defs = 1u,
  .age_depth = 1u, .awr_age = 1, .awr_wt = 2, .goal_tier = 0, .sine = 512, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_LPO_SOS = {
  .name = "sup-lpo-sos", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
  .discount = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
  .rev_pol = 1u, .fsr = 1, .awr_age = 5, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 1.0,
};
// Four lanes of FOF_SUP_EPR for FOF problems outside EPR, which that list
// never reaches: alone they prove problems in 0.02 to 0.1 s that the rest
// of the non-EPR schedule proves late or not at all.
static const FofPpCfg TPTP_EPR_LANES[] = {
  {.name = "epr-lpo", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .fsr = 0, .der = 1, .awr_age = 1, .awr_wt = 16,
   .goal_tier = -1, .sine = -1, .share = 0.30},
  {.name = "epr-prec", .select = CNF_SELECT_VAMP_2, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .kws = FOF_KWS_PRECEDENCE, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.20},
  {.name = "epr-dis-sac", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .fsr = 1, .bsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.25},
  {.name = "epr-ott-21", .select = CNF_SELECT_NEG_LARGEST, .avatar = 0, .sup = 1,
   .discount = 0, .fsr = 0, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.25},
};
// FOF_SUP_SCHEDULE's sup-av alone, the one lane of that list with wins here.
static const FofPpCfg TPTP_CFG_AV = {
  .name = "sup-av", .select = CNF_SELECT_NEGATIVE, .avatar = 1, .sup = 1,
  .discount = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_SINE_REV = {
  .name = "sup-sine-rev", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
  .discount = 1, .spb = FOF_SPB_UNITS, .sos = FOF_SOS_ACTIVE_ALL, .rev_pol = 1u,
  .kws = FOF_KWS_ARITY, .nwc100 = 200u, .fsr = 1, .age_depth = 1u,
  .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &TPTP_SINE_REV, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_SINE_REV_SOS = {
  .name = "sup-sine-rev-sos", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
  .discount = 1, .spb = FOF_SPB_UNITS, .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1u,
  .kws = FOF_KWS_ARITY, .nwc100 = 200u, .fsr = 1, .age_depth = 1u,
  .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .input_eq_resolution = 0u,
  .formula_sine = &TPTP_SINE_REV, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_NATIVE_SOS = {
  .name = "sup-native-sos", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 0, .sup = 1,
  .discount = 1, .sos = FOF_SOS_ACTIVE_ALL, .unfold_defs = 1u, .fsr = 1,
  .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &TPTP_SINE_NSOS, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_NATIVE_S2A = {
  .name = "sup-native-s2a", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
  .discount = 1, .no_br = 1u, .cond = 1u, .fsr = 1, .age_depth = 1u,
  .awr_age = 1, .awr_wt = 1, .goal_tier = 0, .s2a = 1, .sine = -1,
  .input_eq_resolution = 1u, .formula_sine = &TPTP_SINE_S2A, .share = 1.0,
};
// FOF_SUP_VAMP_XTRA's vamp-x-ott-lpo over the equality proxy under RST
// (Vampire's ep, fof_split.c): alone it proves SEU058+1 and SEU136+2,
// which the lane without the proxy does not.  Never claims a model.
static const FofPpCfg TPTP_CFG_EP = {
  .name = "vamp-x-ott-lpo-ep", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
  .discount = 0, .lpo = 1, .sp = FOF_SP_ARITY, .spb = FOF_SPB_GOAL_THEN_UNITS,
  .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512,
  .ep = 3u, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_NOAX = {
  .name = "sup-noax", .select = CNF_SELECT_LARGEST, .avatar = 0, .sup = 1,
  .discount = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
  .goal_tier = -1, .sine = 512, .share = 1.0,
};
// Only the last strategy changes clausification. The rest can run
// while the model builder retains its grounding.
static const AtpSineOptions TPTP_FOCUS_NEG  = {1.0f, 2u, 8u, 1u, 0u};
static const AtpSineOptions TPTP_FOCUS_AGE  = {1.0f, 2u, 4u, 0u, 0u};
static const AtpSineOptions TPTP_FOCUS_INC  = {1.0f, 2u, 4u, 1u, 0u};
static const AtpSineOptions TPTP_FOCUS_NEAR = {2.0f, 2u, 0u, 0u, 0u};
static const AtpSineOptions TPTP_FOCUS_WIDE = {5.0f, 1u, 0u, 0u, 0u};
static const AtpSineOptions TPTP_FOCUS_SOS  = {2.5f, 4u, 0u, 0u, 0u};

static const AtpSineOptions TPTP_FOCUS_PRUNE = {1.5f, 2u, 6u, 1u, 0u};
static const AtpSineOptions TPTP_FOCUS_ORDER = {2.0f, 3u, 8u, 1u, 0u};
static const AtpSineOptions TPTP_FOCUS_URR   = {1.0f, 2u, 0u, 0u, 0u};
static const AtpSineOptions TPTP_FOCUS_LRS   = {2.0f, 3u, 4u, 0u, 0u};

enum {
  FOCUS_NEG, FOCUS_NEAR, FOCUS_AGE, FOCUS_INC, FOCUS_QUEUE, FOCUS_WIDE, FOCUS_SOS,
  FOCUS_ARITY, FOCUS_PRUNE, FOCUS_ORDER, FOCUS_URR, FOCUS_LRS, FOCUS_NEW,
  FOCUS_SUPPORT, FOCUS_ACTIVE, FOCUS_GROUND
};
static const FofPpCfg TPTP_FOF_FOCUS[] = {
  [FOCUS_NEG] = {.name = "focus-neg", .select = CNF_SELECT_E_30, .sup = 1,
    .discount = 1, .fsr = 1, .awr_age = 1, .awr_wt = 8, .goal_tier = -1,
    .sine = -1, .formula_sine = &TPTP_FOCUS_NEG},
  [FOCUS_NEAR] = {.name = "focus-near", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .avatar = 1, .vavatar = 1, .lrs = 1, .discount = 1, .tgt = 2, .alpa = 1,
    .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_NEAR},
  [FOCUS_AGE] = {.name = "focus-age", .select = CNF_SELECT_LOOKAHEAD_11, .sup = 1,
    .fsr = 1, .lrs = 1, .discount = 1, .fgj = 1, .drc = 3, .s2a = 10000, .s2a_formula = 1,
    .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_AGE},
  [FOCUS_INC] = {.name = "focus-inc", .select = CNF_SELECT_LOOKAHEAD_11, .sup = 1,
    .fsr = 1, .lrs = 1, .discount = 1, .fgj = 1, .drc = 3, .s2a = 10000, .s2a_formula = 1,
    .gs = 1, .flr = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1,
    .sine = -1, .formula_sine = &TPTP_FOCUS_INC},
  [FOCUS_QUEUE] = {.name = "focus-queue", .select = CNF_SELECT_VAMP_1002, .sup = 1, .er = 1,
    .fsr = 1, .vpp = {.ss = 1, .st = 3.0f, .sd = 2, .sgt = 8}, .vorder = 1,
    .vq = 1, .discount = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  [FOCUS_WIDE] = {.name = "focus-wide", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .avatar = 1, .vavatar = 1, .lrs = 1, .discount = 1, .tgt = 1, .alpa = 1,
    .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_WIDE},
  [FOCUS_SOS] = {.name = "focus-sos", .select = CNF_SELECT_VAMP_1010, .sup = 1,
    .avatar = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .lpo = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
    .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_SOS},
  [FOCUS_ARITY] = {.name = "focus-arity", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .avatar = 1, .vavatar = 1, .lsd = 20, .rev_pol = 1, .sac = 1,
    .kws = FOF_KWS_ARITY, .vq = 1, .vorder = 1, .awr_age = 1, .awr_wt = 2, .fsr = 1,
    .otter_fd = 2, .otter_fsr = 1, .goal_tier = -1, .sine = -1},
  [FOCUS_PRUNE] = {.name = "focus-prune", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .avatar = 1, .vavatar = 1, .rev_pol = 1, .sac = 1,
    .kws = FOF_KWS_ARITY, .vq = 1, .vorder = 1, .awr_age = 1, .awr_wt = 2, .fsr = 1,
    .otter_fd = 2, .otter_fsr = 1, .goal_tier = -1, .sine = -1,
    .formula_sine = &TPTP_FOCUS_PRUNE},
  [FOCUS_ORDER] = {.name = "focus-order", .select = CNF_SELECT_VAMP_1002, .sup = 1,
    .fsr = 1, .vorder = 1, .vq = 1, .discount = 1, .awr_age = 1, .awr_wt = 1,
    .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_ORDER},
  [FOCUS_URR] = {.name = "focus-urr", .select = CNF_SELECT_NEG_EQ_LARGEST, .sup = 1,
    .fsr = 1, .urr = 2, .der = 1, .discount = 1, .awr_age = 1, .awr_wt = 1,
    .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_URR},
  [FOCUS_LRS] = {.name = "focus-lrs", .select = CNF_SELECT_NEG_EQ_LARGEST, .sup = 1,
    .fsr = 1, .avatar = 1, .lrs = 1, .discount = 1, .awr_age = 1, .awr_wt = 3,
    .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_LRS},
  [FOCUS_SUPPORT] = {.name = "focus-support", .select = CNF_SELECT_VAMP_1010, .sup = 1,
    .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .lpo = 1, .fsr = 1, .otter_fsr = 1, .otter_fd = 2,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_FOCUS_SOS},
  [FOCUS_ACTIVE] = {.name = "focus-active", .select = CNF_SELECT_VAMP_1010, .sup = 1,
    .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .lpo = 1, .fsr = 1, .otter_fsr = 1, .otter_fd = 2,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .vorder = 1, .vq = 1,
    .vpp = {.ss = 1, .st = 2.5f, .sd = 4}},
  [FOCUS_GROUND] = {.name = "focus-ground", .select = CNF_SELECT_VAMP_10, .sup = 1,
    .avatar = 1, .vavatar = 1, .prc = 1, .tgt = 1, .vorder = 1, .vq = 1,
    .awr_age = 1, .awr_wt = 14, .goal_tier = -1, .sine = -1},
  [FOCUS_NEW] = {.name = "focus-new", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .avatar = 1, .vavatar = 1, .lsd = 20, .rev_pol = 1, .sac = 1, .cnf = 1 + FOF_CNF_NEWCNF,
    .kws = FOF_KWS_ARITY, .vq = 1, .vorder = 1, .awr_age = 1, .awr_wt = 2, .fsr = 1,
    .otter_fd = 2, .otter_fsr = 1, .goal_tier = -1, .sine = -1},
};

// These passes keep the original clauses and use the same subsumption
// checks. Vary literal selection, premise selection and passive queues.
enum {
  CLAUSE_REVERSE, CLAUSE_TARGET, CLAUSE_QUEUE, CLAUSE_SUPPORT, CLAUSE_UNIT,
  CLAUSE_POSITIVE, CLAUSE_AGE, CLAUSE_GROUND, CLAUSE_EXT, CLAUSE_GOAL
};
static const FofPpCfg TPTP_CNF_FOCUS[] = {
  [CLAUSE_REVERSE] = {.name = "cnf-reverse", .select = CNF_SELECT_VAMP_1003, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1, .bsr = 1,
    .rev_pol = 1, .drc = 3, .nwc100 = 100, .vpp = {.ss = 1, .sd = 20, .tgt = 1},
    .awr_age = 1, .awr_wt = 64, .goal_tier = -1, .sine = -1},
  [CLAUSE_TARGET] = {.name = "cnf-target", .select = CNF_SELECT_VAMP_10, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .lrs = 1, .avatar = 1, .vavatar = 1, .bd_mode = 1, .vpp = {.tgt = 2},
    .awr_age = 1, .awr_wt = 8, .goal_tier = -1, .sine = -1},
  [CLAUSE_QUEUE] = {.name = "cnf-queue", .select = CNF_SELECT_VAMP_10, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .lpo = 1, .lrs = 1, .avatar = 1, .vavatar = 1, .drc = 1, .sp = FOF_SP_CONST_FREQUENCY,
    .sq_sine = {.on = 1, .ncut = 1, .cut = {4.0f}}, .gtg = FOF_GTG_EXISTS_SYM, .vpp = {.tgt = 1},
    .awr_age = 1, .awr_wt = 7, .goal_tier = -1, .sine = -1},
  [CLAUSE_SUPPORT] = {.name = "cnf-support", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .lpo = 1, .lrs = 1, .avatar = 1, .vavatar = 1, .drc = 1, .sfv_off = 1,
    .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .no_br = 1, .s2a_formula = 1, .s2a = 10000, .s2at = 5.0f,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  [CLAUSE_UNIT] = {.name = "cnf-unit", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .lpo = 1, .drc = 1, .sfv_off = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .no_br = 1,
    .s2a_formula = 1, .s2a = 10000, .s2at = 5.0f,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  [CLAUSE_POSITIVE] = {.name = "cnf-positive", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .rev_pol = 1, .lpo = 1, .lrs = 1, .avatar = 1, .vavatar = 1, .flr = 1,
    .sq_pos = {.on = 1, .nratio = 2, .ratio = {128u, 1u}}, .vpp = {.ss = 1, .sd = 1},
    .gtg = FOF_GTG_EXISTS_ALL, .gtgl = 2, .gtgl_explicit = 1,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  [CLAUSE_AGE] = {.name = "cnf-age", .select = CNF_SELECT_VAMP_10, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .lpo = 1, .lrs = 1, .avatar = 1, .vavatar = 1, .amm_off = 1,
    .s2a_formula = 1, .s2a = 10000, .s2at = 3.0f,
    .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  [CLAUSE_GROUND] = {.name = "cnf-ground", .select = CNF_SELECT_VAMP_10, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .avatar = 1, .vavatar = 1, .tgt = 1, .prc = 1,
    .awr_age = 1, .awr_wt = 14, .goal_tier = -1, .sine = -1},
  [CLAUSE_GOAL] = {.name = "cnf-goal", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .rev_pol = 1, .lrs = 1, .gs = 1, .sq_sine = {.on = 1},
    .gtg = FOF_GTG_EXISTS_ALL, .gtgl = 4, .gtgl_explicit = 1,
    .awr_age = 1, .awr_wt = 3, .goal_tier = -1, .sine = -1},
  [CLAUSE_EXT] = {.name = "cnf-ext", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
    .vorder = 1, .vq = 1, .discount = 1, .age_depth = 1, .der = 1, .fsr = 1,
    .avatar = 1, .vavatar = 1, .er = 1, .prc = 1,
    .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
};

// Vampire 5.0.1's casc strategies, each run as tools/casc/vstrat.py maps it
// onto the clausal engine (its string above it; options the engine lacks are
// left out).  They won 960 of the 1,000 problems Vampire proves at 15 s and
// this portfolio did not (tools/casc/vampire_winners_gap15.tsv); alone, 26
// of the 40 most frequent winners proved 318 of the 733 such problems that
// take the clausal path within 3 s, 164 within 0.3 s.  tools/casc/fit_inproc.py
// picked these seven and their shares from those runs, after FOF_SUP_VAMP,
// against the problems the phase delays past the wall.
static const AtpSineOptions TPTP_SINE_VC1 = {3.0f, 10u, 0u, 0u};
static const AtpSineOptions TPTP_SINE_VC2 = {1.0f, 0u, 8u, 0u};
static const AtpSineOptions TPTP_SINE_VC3 = {1.0f, 1u, 50u, 0u};
static const AtpSineOptions TPTP_SINE_VC4 = {1.0f, 0u, 0u, 0u};
static const AtpSineOptions TPTP_SINE_VC5 = {1.0f, 2u, 10u, 0u};
static const AtpSineOptions TPTP_SINE_VC6 = {1.0f, 20u, 8u, 0u};
static const FofPpCfg TPTP_VCASC_LANES[] = {
  // dis+1010_3_tgt=full:plsq=on:drc=off:fde=unused:sp=arity:acc=on:nwc=20:flr=on:sac=on:avsqc=2:s2pl=on:st=3:avsq=on:s2at=5:avsqr=52993,1048576:sd=10:gtg=exists_sym:ss=axioms
  {.name = "vc-dis+1010_3", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .sp = FOF_SP_ARITY, .der = 1, .age_depth = 1, .bd_mode = 2, .nwc100 = 2000,
   .unfold_defs = 1, .tgt = 1, .input_eq_resolution = 1, .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1,
   .awr_age = 1, .awr_wt = 3, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC1,
   .share = 0.323},
  // ott+10_1_drc=ordering:urr=on:br=off:s2a=on:cond=on:gtg=position:ss=axioms:sgt=8
  {.name = "vc-ott+10_1", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .sp = FOF_SP_FREQUENCY, .s2a = 1, .urr = 2, .der = 1, .cond = 1, .no_br = 1, .age_depth = 1,
   .bd_mode = 2, .unfold_defs = 1, .input_eq_resolution = 1, .bs_off = 1, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC2, .share = 0.065},
  // lrs+10_3_tgt=ground:fde=none:sp=reverse_arity:lcm=predicate:sd=1:av=off:ss=axioms:sgt=50
  {.name = "vc-lrs+10_3", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .sp = FOF_SP_REVERSE_ARITY, .der = 1, .age_depth = 1, .bd_mode = 2, .tgt = 1,
   .input_eq_resolution = 1, .lcm = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 3,
   .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC3, .share = 0.290},
  // lrs+34_16:1_anc=all_dependent:to=lpo:sp=unary_first:sos=on:urr=full:fd=off:sac=on:aac=none:bd=preordered:ss=axioms
  {.name = "vc-lrs+34_16:1", .select = CNF_SELECT_E_34, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lpo = 1, .sp = FOF_SP_UNARY_FIRST, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2,
   .der = 1, .age_depth = 1, .fd_mode = 2, .bd_mode = 1, .unfold_defs = 1, .input_eq_resolution = 1,
   .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 16, .awr_wt = 1, .goal_tier = -1,
   .sine = -1, .formula_sine = &TPTP_SINE_VC4, .share = 0.065},
  // dis-1010_1_anc=none:sims=off:etr=on:sos=on:spb=units:nwc=2:sd=2:kws=arity:aac=none:ss=axioms:sgt=10
  {.name = "vc-dis-1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_UNITS, .kws = FOF_KWS_ARITY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .der = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .nwc100 = 200, .unfold_defs = 1,
   .input_eq_resolution = 1, .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC5, .share = 0.097},
  // lrs+1010_4_to=lpo:drc=off:sp=weighted_frequency:spb=goal_then_units:nwc=5:lftc=50:s2a=on:fgj=on:bd=all
  {.name = "vc-lrs+1010_4", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_WEIGHTED_FREQUENCY, .spb = FOF_SPB_GOAL_THEN_UNITS, .s2a = 1,
   .der = 1, .age_depth = 1, .fgj = 1, .nwc100 = 500, .unfold_defs = 1, .drc = 1, .bs_off = 1,
   .fsr = 1, .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .share = 0.065},
  // lrs-1002_1_sd=20:ss=axioms:sgt=8
  {.name = "vc-lrs-1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .sp = FOF_SP_FREQUENCY, .der = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .unfold_defs = 1, .input_eq_resolution = 1, .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC6,
   .share = 0.097},
};

// Three more of the casc winners, run after TPTP_VCASC_LANES.  None uses
// lrs (the limited resource strategy, which plans against its own wall), so
// their 3 s runs alone predict what a shorter slot decides.
// tools/casc/fit_inproc.py picked the first two from 66 such candidates
// against the traces of the portfolio with TPTP_VCASC_LANES.
static const AtpSineOptions TPTP_SINE_VC7 = {9.0f, 0u, 0u, 0u};
static const AtpSineOptions TPTP_SINE_VC8 = {1.0f, 0u, 20u, 0u};
static const FofPpCfg TPTP_VCASC2_LANES[] = {
  // dis+1011_93_tgt=ground:spb=goal_then_units:lsd=100:nwc=1.2:lftc=20:kws=inv_precedence:bs=on:av=off
  {.name = "vc-dis+1011_93", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL_THEN_UNITS,
   .kws = FOF_KWS_INV_PRECEDENCE, .der = 1, .age_depth = 1, .bd_mode = 2, .nwc100 = 120,
   .unfold_defs = 1, .tgt = 1, .vq = 1, .drc = 1, .fsr = 1, .awr_age = 1, .awr_wt = 93,
   .goal_tier = -1, .sine = -1, .share = 0.667},
  // dis-1010_2:3_sfv=off:fde=unused:sp=reverse_frequency:flr=on:st=9:av=off:ss=axioms
  {.name = "vc-dis-1010_2:3", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .sp = FOF_SP_REVERSE_FREQUENCY, .der = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .unfold_defs = 1, .input_eq_resolution = 1, .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1,
   .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC7,
   .share = 0.250},
  // dis-1011_10_tgt=ground:plsq=on:lsd=10:nwc=5:s2agt=64:s2a=on:av=off:ss=axioms:sgt=20
  {.name = "vc-dis-1011_10", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .s2a = 1, .der = 1, .rev_pol = 1, .age_depth = 1,
   .bd_mode = 2, .nwc100 = 500, .unfold_defs = 1, .tgt = 1, .input_eq_resolution = 1, .vq = 1,
   .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 10, .goal_tier = -1, .sine = -1,
   .formula_sine = &TPTP_SINE_VC8, .share = 0.083},
};

// A lane of FOF_SUP_VAMP and one of FOF_SUP_VAMP_XTRA in the other mode of
// Vampire's passive container and generation order (TPTP_VORDER_LANES), run
// after TPTP_VCASC2_LANES: vamp-lpo-sac with them, vamp-x-urrs2a without them.
static const FofPpCfg TPTP_VORDER_DUAL_LANES[] = {
  {.name = "vamp-lpo-sac-vo", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL, .fsr = 1,
   .age_depth = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 1.0},
  {.name = "vamp-x-urrs2a-nv", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sp = FOF_SP_OCCURRENCE, .fsr = 1, .der = 1, .urr = 2, .no_br = 1,
   .s2a = 10000, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 2.0},
};

// Vampire 5.1.2's casc strategies as tools/casc/vstrat.py follow maps them, each with the clauses
// Vampire makes of the formulas. TPTP_SMALL_SLOTS and TPTP_LARGE_SLOTS run them.
static const FofPpCfg TPTP_VS_LANES[] = {
  //  dis+10_3:10_to=lpo:flr=on:sac=on:ep=RST
  {.name = "vs-dis+10_3:10", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 1, .sac = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .age_depth = 1, .bd_mode = 2, .ep = 3, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1,
   .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 3, .awr_wt = 10, .goal_tier = -1,
   .sine = -1},
  // lrs+10_16:1_bsr=unit_only:sp=reverse_frequency:lcm=predicate:avsq=on:bs=unit_only:kws=inv_frequency:gtg=exists_sym
  {.name = "vs-lrs+10_16:1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .kws = FOF_KWS_INV_FREQUENCY, .bsr = 2, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .lcm = 1, .drc = 1,
   .bs_unit = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 4, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 4.6189f, .sq_avatar = {.on = 1}, .fsr = 1,
   .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+2_64_to=lpo:sas=cadical:sos=on:sac=on:st=1.5:aac=none:ss=on:ssat=axiom
  {.name = "vs-lrs+2_64", .select = CNF_SELECT_VAMP_2, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .add = 2, .cnf = 4,
   .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .st = 1.5f}, .lrs_horizon = 24.2424f,
   .fsr = 1, .awr_age = 1, .awr_wt = 64, .goal_tier = -1, .sine = -1},
  //  dis-1010_1_anc=none:sims=off:etr=on:sos=on:nwc=2:sd=2:kws=arity:aac=none:ss=on:sgt=10
  {.name = "vs-dis-1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_ARITY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .etr = 1,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .sims_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .anc = 1,
   .add = 2, .nwc100 = 200, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1,
   .sd = 2, .sgt = 10, .st = 1.0f}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // lrs+1011_8:1_plsq=on:plsqc=3:sp=reverse_arity:erd=off:plsqr=32,1:lcm=reverse:acc=on:flr=on:slsq=on:s2a=on:kws=precedence:ep=RS:nm=32
  {.name = "vs-lrs+1011_8:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_ARITY,
   .kws = FOF_KWS_PRECEDENCE, .s2a_formula = 1, .erd_off = 1, .age_depth = 1, .bd_mode = 2, .ep = 2,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .lcm = 2,
   .drc = 1, .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2,
   .cnf = 4, .nm = 32, .vpp = {.fde = 1, .updr = 1}, .lrs_horizon = 22.4719f, .sq_pos = {.on = 1,
   .ncut = 1, .cut = {3.0f}, .nratio = 2, .ratio = {32u, 1u}}, .sq_sine = {.on = 1}, .fsr = 1,
   .awr_age = 8, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs-1002_1_sd=20:ss=on:sgt=8
  {.name = "vs-lrs-1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .rev_pol = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1,
   .sd = 20, .sgt = 8, .st = 1.0f}, .lrs_horizon = 3.1201f, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  lrs+1002_1_to=lpo:sos=on:sd=3:ss=on:sgt=16
  {.name = "vs-lrs+1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 3, .sgt = 16, .st = 1.0f},
   .lrs_horizon = 1.1947f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+1010_1024_tgt=ground:sp=reverse_frequency:nm=16:av=off:ss=on
  {.name = "vs-dis+1010_1024", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1, .bs_off = 1, .cnf = 4,
   .nm = 16, .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 1.0f}, .fsr = 1,
   .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1},
  // dis-1011_1_tgt=full:prc=on:bsd=on:sp=unary_first:avsql=on:acc=on:fd=preordered:avsqc=1:st=4:avsq=on:kws=precedence:avsqr=1,16:bd=all:ins=10:ss=on
  {.name = "vs-dis-1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_UNARY_FIRST, .kws = FOF_KWS_PRECEDENCE,
   .bsd = 1, .rev_pol = 1, .age_depth = 1, .fd_mode = 1, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .prc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.tgt = 2, .ins = 10,
   .fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 4.0f}, .sq_avatar = {.on = 1, .layered = 1,
   .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {1u, 16u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  dis+1011_93_tgt=ground:lsd=100:nwc=1.2:lftc=20:bs=on:kws=inv_precedence:av=off
  {.name = "vs-dis+1011_93", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lsd = 100, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .kws = FOF_KWS_INV_PRECEDENCE, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 1, .nwc100 = 120, .cnf = 4, .nm = 8, .vpp = {.tgt = 1, .fde = 1,
   .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 93, .goal_tier = -1, .sine = -1},
  //  lrs-1011_1_st=5:avsq=on:avsqr=1,16:ep=R:ss=on:ssat=axiom
  {.name = "vs-lrs-1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .rev_pol = 1,
   .age_depth = 1, .bd_mode = 2, .ep = 1, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1,
   .updr = 1, .erd = 1, .ss = 2, .st = 5.0f}, .lrs_horizon = 11.4286f, .sq_avatar = {.on = 1,
   .nratio = 2, .ratio = {1u, 16u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  //  dis-1011_10_tgt=ground:plsq=on:lsd=10:nwc=5:s2agt=64:s2a=on:av=off:ss=on:sgt=20
  {.name = "vs-dis-1011_10", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lsd = 10, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1,
   .s2agt = 64, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .drc = 1, .bs_off = 1, .nwc100 = 500, .cnf = 4, .nm = 8,
   .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1, .ss = 1, .sgt = 20, .st = 1.0f},
   .sq_pos = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 10, .goal_tier = -1, .sine = -1},
  // lrs+34_16:1_anc=all_dependent:to=lpo:sp=unary_first:sos=on:urr=full:fd=off:sac=on:aac=none:bd=preordered:ss=on
  {.name = "vs-lrs+34_16:1", .select = CNF_SELECT_E_34, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_UNARY_FIRST,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .age_depth = 1, .fd_mode = 2, .bd_mode = 1,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .aac_none = 1, .anc = 2, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1,
   .ss = 1, .st = 1.0f}, .lrs_horizon = 7.722f, .fsr = 1, .awr_age = 16, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  lrs+1010_1_fde=unused:sos=on:urr=ec_only:sac=on:gtgl=3:sd=2:gtg=exists_all:ss=on
  {.name = "vs-lrs+1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 3, .gtgl = 3, .cnf = 4,
   .nm = 8, .vpp = {.fde = 2, .updr = 1, .erd = 1, .ss = 1, .sd = 2, .st = 1.0f},
   .lrs_horizon = 1.9685f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  ott+1002_10_sfv=off:tgt=full:nwc=1:newcnf=on:kws=inv_arity:fsd=on:bd=preordered
  {.name = "vs-ott+1002_10", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_INV_ARITY, .fsd = 1,
   .age_depth = 1, .bd_mode = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .sfv_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .nwc100 = 100, .cnf = 5, .nm = 8, .vpp = {.tgt = 2,
   .fde = 1, .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 10, .goal_tier = -1,
   .sine = -1},
  // lrs+1011_3:1_to=lpo:plsq=on:plsqc=1:sp=reverse_frequency:sos=on:plsqr=64,1:fd=preordered:rp=on:aac=none:bd=all:ins=1
  {.name = "vs-lrs+1011_3:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .age_depth = 1, .fd_mode = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .add = 2, .cnf = 4, .nm = 8,
   .vpp = {.ins = 1, .fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 3.4843f, .sq_pos = {.on = 1,
   .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {64u, 1u}}, .fsr = 1, .awr_age = 3, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  // dis+1011_32_anc=all:to=lpo:drc=off:sp=reverse_frequency:fs=off:fd=preordered:sac=on:nicw=on:avsq=on:add=on:bd=preordered:fsr=off
  {.name = "vs-dis+1011_32", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .sac = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .age_depth = 1, .fd_mode = 1, .bd_mode = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 2,
   .bs_off = 1, .fs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .anc = 3, .add = 1,
   .nicw = 1, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .sq_avatar = {.on = 1},
   .fsr = 0, .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1},
  //  dis-1011_128_urr=on:bce=on:fd=off:av=off:fsr=off
  {.name = "vs-dis-1011_128", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .urr = 3, .bce = 1,
   .rev_pol = 1, .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 0,
   .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  //  ott+10_1_drc=ordering:urr=on:br=off:cond=on:s2a=on:gtg=position:ss=on:sgt=8
  {.name = "vs-ott+10_1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .urr = 3, .cond = 1,
   .no_br = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 3, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 5, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sgt = 8, .st = 1.0f}, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+4_1_sfv=off:sosts=on:sos=on:av=off
  {.name = "vs-lrs+4_1", .select = CNF_SELECT_VAMP_4, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
   .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .sfv_off = 1, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 87.4317f, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis-1011_1_anc=none:to=lpo:plsq=on:prc=on:plsqc=3:fdtod=off:sp=reverse_frequency:sos=on:plsqr=2804223,1048576:lsd=20:nwc=1:flr=on:prac=on:cond=fast:st=3:gtgl=2:bs=unit_only:ep=RS:nm=10:ins=25:amm=off:gtg=all:ss=on:ssat=axiom
  {.name = "vs-dis-1011_1b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lsd = 20, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .cond = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .ep = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .prc = 1, .bs_unit = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .amm_off = 1,
   .anc = 1, .add = 2, .gtg = 1, .gtgl = 2, .nwc100 = 100, .cnf = 4, .nm = 10, .vpp = {.ins = 25,
   .fde = 1, .updr = 1, .erd = 1, .ss = 2, .st = 3.0f}, .sq_pos = {.on = 1, .ncut = 1,
   .cut = {3.0f}, .nratio = 2, .ratio = {2804223u, 1048576u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  lrs-1011_1_sos=on:sd=1:ss=on:sgt=64
  {.name = "vs-lrs-1011_1b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .sgt = 64,
   .st = 1.0f}, .lrs_horizon = 0.9648f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // lrs+1002_5:4_plsq=on:sims=off:sp=const_frequency:sos=on:fs=off:plsqr=256,1:acc=on:fd=off:s2agt=32:s2a=on:aac=none:fsr=off
  {.name = "vs-lrs+1002_5:4", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .s2a_formula = 1, .s2agt = 32, .age_depth = 1, .fd_mode = 2,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 1,
   .bs_off = 1, .fs_off = 1, .sims_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .aac_none = 1, .acc = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .lrs_horizon = 32.2581f, .sq_pos = {.on = 1, .nratio = 2, .ratio = {256u, 1u}}, .fsr = 0,
   .awr_age = 5, .awr_wt = 4, .goal_tier = -1, .sine = -1},
  // dis+1011_12:1_bsr=unit_only:plsq=on:plsqc=2:sos=on:fs=off:plsqr=32,1:lsd=20:fd=off:s2a=on:nm=16:fsr=off:amm=off
  {.name = "vs-dis+1011_12:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lsd = 20, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .s2a_formula = 1, .bsr = 2, .age_depth = 1, .fd_mode = 2,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .fs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .amm_off = 1, .add = 2, .cnf = 4,
   .nm = 16, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .sq_pos = {.on = 1, .ncut = 1, .cut = {2.0f},
   .nratio = 2, .ratio = {32u, 1u}}, .fsr = 0, .awr_age = 12, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  //  lrs+11_128_lcm=predicate:nwc=20:slsqc=4:slsq=on:cts=off:slsql=off:nm=2:av=off:fsr=off
  {.name = "vs-lrs+11_128", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .lcm = 1, .drc = 1,
   .bs_off = 1, .nwc100 = 2000, .cnf = 4, .nm = 2, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .lrs_horizon = 11.236f, .sq_sine = {.on = 1, .layered = 2, .ncut = 1, .cut = {4.0f}}, .fsr = 0,
   .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  //  dis-1010_2:3_sfv=off:fde=unused:sp=reverse_frequency:flr=on:st=9:av=off:ss=on
  {.name = "vs-dis-1010_2:3", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .rev_pol = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1,
   .bs_off = 1, .sfv_off = 1, .flr = 1, .cnf = 4, .nm = 8, .vpp = {.fde = 2, .updr = 1, .erd = 1,
   .ss = 1, .st = 9.0f}, .fsr = 1, .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = -1},
  //  ott+1010_1_to=lpo:fde=none:sos=on:urr=on:st=2.5:cts=off:sd=4:ins=10:gsp=on:ss=on
  {.name = "vs-ott+1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .urr = 3, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.gsp = 1,
   .ins = 10, .updr = 1, .erd = 1, .ss = 1, .sd = 4, .st = 2.5f}, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+11_4_prc=on:fd=preordered:kws=arity_squared:av=off
  {.name = "vs-dis+11_4", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_ARITY_SQUARED,
   .age_depth = 1, .fd_mode = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1,
   .prc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 1,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1},
  //  dis+1010_4_sos=on:sac=on:sd=1:ss=on
  {.name = "vs-dis+1010_4", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 1.0f}, .fsr = 1, .awr_age = 1,
   .awr_wt = 4, .goal_tier = -1, .sine = -1},
  // dis+1010_3_tgt=full:plsq=on:drc=off:fde=unused:sp=arity:acc=on:nwc=20:flr=on:avsqc=2:sac=on:s2pl=on:st=3:avsq=on:s2at=5:sd=10:avsqr=52993,1048576:gtg=exists_sym:ss=on
  {.name = "vs-dis+1010_3", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_ARITY, .s2pl = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 2,
   .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2, .gtg = 4,
   .nwc100 = 2000, .cnf = 4, .nm = 8, .vpp = {.tgt = 2, .fde = 2, .updr = 1, .erd = 1, .ss = 1,
   .sd = 10, .st = 3.0f}, .s2at = 5.0f, .sq_pos = {.on = 1}, .sq_avatar = {.on = 1, .ncut = 1,
   .cut = {2.0f}, .nratio = 2, .ratio = {52993u, 1048576u}}, .fsr = 1, .awr_age = 1, .awr_wt = 3,
   .goal_tier = -1, .sine = -1},
  //  dis+10_1_s2agt=32:st=3:s2a=on:sd=1:gtg=position:ss=on
  {.name = "vs-dis+10_1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2agt = 32,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .gtg = 5, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1,
   .st = 3.0f}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+1004_1_sosts=on:sp=occurrence:sos=on:erd=off:aac=none:ep=RS
  {.name = "vs-lrs+1004_1", .select = CNF_SELECT_VAMP_1004, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sos = FOF_SOS_ACTIVE_ALL, .erd_off = 1, .age_depth = 1,
   .bd_mode = 2, .ep = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .aac_none = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1}, .lrs_horizon = 9.1743f,
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+10_1_plsq=on:plsqc=1:plsqr=32,1:st=2:sd=1:bd=all:sup=off:ss=on
  {.name = "vs-dis+10_1b", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 0, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .input_eq_resolution = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1,
   .ss = 1, .sd = 1, .st = 2.0f}, .sq_pos = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2,
   .ratio = {32u, 1u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+21_1_to=lpo:slsqr=16,1:fs=off:acc=on:alpa=true:slsq=on:sd=3:aac=none:doe=on:fsr=off:sup=off:ss=on:er=filter:ssat=axiom:sgt=10
  {.name = "vs-lrs+21_1", .select = CNF_SELECT_SPASS_21, .avatar = 1, .sup = 0, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .split_entry = 1, .drc = 1, .doe = 1, .bs_off = 1, .fs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .alpa = 1, .aac_none = 1, .acc = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.fde = 1,
   .updr = 1, .erd = 1, .ss = 2, .sd = 3, .sgt = 10, .st = 1.0f}, .lrs_horizon = 31.746f,
   .sq_sine = {.on = 1, .nratio = 2, .ratio = {16u, 1u}}, .fsr = 0, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  // dis-1011_1_plsq=on:drc=off:fde=none:bsd=on:lma=off:plsqr=1,2:bce=on:rp=on:nwc=20:st=10:bs=unit_only:doe=on:av=off:ss=on:er=filter:ssat=axiom:sgt=88
  {.name = "vs-dis-1011_1c", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .bsd = 1, .bce = 1,
   .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 2, .doe = 1, .bs_unit = 1, .nwc100 = 2000, .cnf = 4, .nm = 8,
   .vpp = {.updr = 1, .erd = 1, .ss = 2, .sgt = 88, .st = 10.0f}, .sq_pos = {.on = 1, .nratio = 2,
   .ratio = {1u, 2u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+1011_1_slsqr=8,1:fd=off:kmz=on:flr=on:slsq=on:sac=on:st=2:sd=30:aac=none:ep=RS:ss=on:sgt=10
  {.name = "vs-dis+1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1,
   .fd_mode = 2, .bd_mode = 2, .ep = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 1, .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .aac_none = 1, .add = 2, .kmz = 1, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1,
   .ss = 1, .sd = 30, .sgt = 10, .st = 2.0f}, .sq_sine = {.on = 1, .nratio = 2, .ratio = {8u, 1u}},
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+1011_32_tgt=full:alpa=true:st=5:sd=1:ss=on:er=filter:ssat=axiom
  {.name = "vs-lrs+1011_32", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .alpa = 1, .add = 2, .cnf = 4, .nm = 8, .vpp = {.tgt = 2, .fde = 1, .updr = 1,
   .erd = 1, .ss = 2, .sd = 1, .st = 5.0f}, .lrs_horizon = 18.6916f, .fsr = 1, .awr_age = 1,
   .awr_wt = 32, .goal_tier = -1, .sine = -1},
  //  lrs-1010_8_tgt=ground:drc=off:br=off:slsq=on:kws=frequency:ss=on
  {.name = "vs-lrs-1010_8", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_FREQUENCY,
   .no_br = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 2,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 1.0f}, .lrs_horizon = 22.7273f,
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 8, .goal_tier = -1, .sine = -1},
  // lrs+10_1_plsq=on:s2agt=16:slsqc=1:slsq=on:st=5:s2a=on:sd=3:av=off:gtg=exists_top:ss=on
  {.name = "vs-lrs+10_1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2agt = 16,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .gtg = 2, .cnf = 4,
   .nm = 8, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 3, .st = 5.0f},
   .lrs_horizon = 4.5506f, .sq_pos = {.on = 1}, .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}},
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+10_1_sos=on:sd=2:gtg=position:ss=on
  {.name = "vs-lrs+10_1b", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 5, .cnf = 4, .nm = 8, .vpp = {.fde = 1, .updr = 1,
   .erd = 1, .ss = 1, .sd = 2, .st = 1.0f}, .lrs_horizon = 14.8148f, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+1002_16:1_sos=on:acc=on:urr=full:fd=off:newcnf=on:sd=1:sup=off:ss=on:ssat=axiom
  {.name = "vs-lrs+1002_16:1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 0, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .urr = 2, .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2, .cnf = 5, .nm = 8,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sd = 1, .st = 1.0f}, .lrs_horizon = 1.3184f,
   .fsr = 1, .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis-1010_4096_sp=occurrence:erd=off:newcnf=on:st=-1:gtgl=4:sd=1:av=off:gtg=exists_sym:ss=on:ssat=axiom
  {.name = "vs-dis-1010_4096", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .erd_off = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1, .bs_off = 1, .gtg = 4,
   .gtgl = 4, .cnf = 5, .nm = 8, .vpp = {.fde = 1, .updr = 1, .ss = 2, .sd = 1, .st = -1.0f},
   .fsr = 1, .awr_age = 1, .awr_wt = 4096, .goal_tier = -1, .sine = -1},
  //  ott+1011_2_lsd=20:rp=on:sac=on:newcnf=on:kws=arity:er=filter
  {.name = "vs-ott+1011_2", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lsd = 20, .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .kws = FOF_KWS_ARITY, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 5, .nm = 8, .vpp = {.fde = 1, .updr = 1,
   .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1},
  //  lrs+0_1_tgt=full:kws=precedence:bd=all:av=off:gtg=exists_all
  {.name = "vs-lrs+0_1", .select = CNF_SELECT_VAMP_0, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_PRECEDENCE,
   .age_depth = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .gtg = 3, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.tgt = 2, .fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 6.689f, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  ott+10_1_sp=occurrence:urr=on:br=off:st=5:sd=1:bd=all:ss=on
  {.name = "vs-ott+10_1b", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lma = 1, .lma_explicit = 1, .urr = 3, .no_br = 1, .age_depth = 1, .input_eq_resolution = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 5.0f}, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+21_1024_to=lpo:aac=none:ep=R
  {.name = "vs-dis+21_1024", .select = CNF_SELECT_SPASS_21, .avatar = 1, .sup = 1, .discount = 1,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2,
   .ep = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1024,
   .goal_tier = -1, .sine = -1},
  //  lrs+1010_4_to=lpo:drc=off:nwc=5:lftc=50:s2a=on:fgj=on:bd=all
  {.name = "vs-lrs+1010_4", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .lftc = 50, .lftc_explicit = 1,
   .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .age_depth = 1, .fgj = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 2, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .nwc100 = 500, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 16.3265f, .fsr = 1,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1},
  //  ott+1002_1_to=lpo:plsq=on:drc=off:sp=reverse_frequency:plsql=on:fd=preordered:ins=1
  {.name = "vs-ott+1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .age_depth = 1,
   .fd_mode = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 2, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.ins = 1, .fde = 1, .updr = 1, .erd = 1},
   .sq_pos = {.on = 1, .layered = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // dis+11_5_bsr=on:tgt=ground:sos=on:foolp=on:erd=off:s2pl=on:gtgl=3:s2at=3:av=off:gtg=exists_sym
  {.name = "vs-dis+11_5", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .s2pl = 1,
   .bsr = 1, .erd_off = 1, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .gtg = 4, .gtgl = 3, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1,
   .fde = 1, .updr = 1}, .s2at = 3.0f, .fsr = 1, .awr_age = 1, .awr_wt = 5, .goal_tier = -1,
   .sine = -1},
  //  lrs-34_4_fs=off:lcm=predicate:fd=off:aac=none:fsr=off:amm=off:er=known
  {.name = "vs-lrs-34_4", .select = CNF_SELECT_E_34, .avatar = 1, .sup = 1, .discount = 0, .lrs = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .rev_pol = 1, .age_depth = 1, .fd_mode = 2,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .lcm = 1,
   .drc = 1, .bs_off = 1, .fs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1,
   .amm_off = 1, .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1,
   .erd = 1}, .lrs_horizon = 19.9005f, .fsr = 0, .awr_age = 1, .awr_wt = 4, .goal_tier = -1,
   .sine = -1},
  //  lrs+10_4_to=lpo:drc=off:sp=occurrence:s2a=on:fgj=on:bd=preordered:fsr=off
  {.name = "vs-lrs+10_4", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .s2a_formula = 1, .age_depth = 1, .bd_mode = 1,
   .fgj = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 2,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 11.2045f, .fsr = 0,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1},
  //  dis+10_2:3_to=lpo:sp=unary_first:acc=on:urr=ec_only:fd=off:sac=on:fgj=on:fsr=off
  {.name = "vs-dis+10_2:3", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_UNARY_FIRST, .urr = 1,
   .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .fgj = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2, .cnf = 4,
   .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 0, .awr_age = 2,
   .awr_wt = 3, .goal_tier = -1, .sine = -1},
  // dis+3_3_tgt=full:sp=reverse_frequency:erd=off:slsq=on:st=2:av=off:ss=on:ssat=axiom:sgt=10
  {.name = "vs-dis+3_3", .select = CNF_SELECT_VAMP_3, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .erd_off = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1,
   .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 2, .fde = 1, .updr = 1, .ss = 2,
   .sgt = 10, .st = 2.0f}, .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 3,
   .goal_tier = -1, .sine = -1},
  //  dis+1011_2:3_sosts=on:sos=on:sd=1:av=off:ss=on:ssat=axiom:sgt=16
  {.name = "vs-dis+1011_2:3", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1,
   .ss = 2, .sd = 1, .sgt = 16, .st = 1.0f}, .fsr = 1, .awr_age = 2, .awr_wt = 3, .goal_tier = -1,
   .sine = -1},
  //  lrs-1011_3_gs=on:slsq=on:lwlo=on:gtgl=4:bd=all:av=off:gtg=exists_all
  {.name = "vs-lrs-1011_3", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .gs = 1,
   .rev_pol = 1, .age_depth = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .gtg = 3, .gtgl = 4, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 28.5459f,
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 3, .goal_tier = -1, .sine = -1},
  //  lrs+10_2_tgt=ground:plsq=on:plsqr=1,1:sac=on
  {.name = "vs-lrs+10_2", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1},
   .lrs_horizon = 2.4338f, .sq_pos = {.on = 1, .nratio = 2, .ratio = {1u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1},
  // lrs+10_7_to=lpo:tgt=ground:drc=off:fde=none:sp=const_frequency:slsqc=4:slsq=on:bd=all:gtg=exists_sym
  {.name = "vs-lrs+10_7", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY, .age_depth = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 2,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 4, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.tgt = 1, .updr = 1, .erd = 1}, .lrs_horizon = 9.1103f,
   .sq_sine = {.on = 1, .ncut = 1, .cut = {4.0f}}, .fsr = 1, .awr_age = 1, .awr_wt = 7,
   .goal_tier = -1, .sine = -1},
  //  lrs+3_11:1_plsq=on:erd=off:urr=on:br=off:s2a=on:s2at=7:sd=1:ep=RS:ss=on:sgt=16
  {.name = "vs-lrs+3_11:1", .select = CNF_SELECT_VAMP_3, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .urr = 3,
   .erd_off = 1, .no_br = 1, .age_depth = 1, .bd_mode = 2, .ep = 2, .input_eq_resolution = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .ss = 1, .sd = 1, .sgt = 16, .st = 1.0f},
   .s2at = 7.0f, .lrs_horizon = 13.8889f, .sq_pos = {.on = 1}, .fsr = 1, .awr_age = 11, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  lrs+1011_1_sfv=off:to=lpo:fde=none:sosts=on:sos=on:urr=on:br=off:s2a=on:s2at=5
  {.name = "vs-lrs+1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_ALL, .s2a_formula = 1, .urr = 3, .no_br = 1, .age_depth = 1, .bd_mode = 2,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .sfv_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4,
   .nm = 8, .max_lits = 255, .vpp = {.updr = 1, .erd = 1}, .s2at = 5.0f, .lrs_horizon = 2.0101f,
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+21_16:1_bsr=unit_only:to=lpo:plsq=on:sp=unary_first:fd=off:av=off
  {.name = "vs-lrs+21_16:1", .select = CNF_SELECT_SPASS_21, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_UNARY_FIRST, .bsr = 2,
   .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 2.2637f, .sq_pos = {.on = 1}, .fsr = 1,
   .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs-1011_7:8_drc=off:fgj=on:bd=preordered
  {.name = "vs-lrs-1011_7:8", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .rev_pol = 1,
   .age_depth = 1, .bd_mode = 1, .fgj = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 2, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1,
   .erd = 1}, .lrs_horizon = 0.9692f, .fsr = 1, .awr_age = 7, .awr_wt = 8, .goal_tier = -1,
   .sine = -1},
  //  dis-1003_64_bsr=on:tgt=ground:drc=ordering:foolp=on:nwc=1:sd=20:av=off:ss=on
  {.name = "vs-dis-1003_64", .select = CNF_SELECT_VAMP_1003, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .bsr = 1, .rev_pol = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 3,
   .bs_off = 1, .nwc100 = 100, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1, .fde = 1,
   .updr = 1, .erd = 1, .ss = 1, .sd = 20, .st = 1.0f}, .fsr = 1, .awr_age = 1, .awr_wt = 64,
   .goal_tier = -1, .sine = -1},
  // lrs+10_1_sp=occurrence:urr=on:br=off:st=1.2:s2a=on:s2at=2:sd=3:ss=on:ssat=axiom:sgt=20
  {.name = "vs-lrs+10_1c", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .s2a_formula = 1, .urr = 3, .no_br = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1,
   .erd = 1, .ss = 2, .sd = 3, .sgt = 20, .st = 1.2f}, .s2at = 2.0f, .lrs_horizon = 4.008f,
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+10_1_to=lpo:sp=reverse_frequency:flr=on:slsq=on:s2at=3:bd=all
  {.name = "vs-lrs+10_1d", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .age_depth = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .s2at = 3.0f, .lrs_horizon = 25.0f,
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+21_1_fde=none:sos=on:lcm=predicate:kws=precedence:ss=on:ssat=axiom:sgt=14
  {.name = "vs-lrs+21_1b", .select = CNF_SELECT_SPASS_21, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_PRECEDENCE,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .lcm = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.updr = 1, .erd = 1, .ss = 2, .sgt = 14, .st = 1.0f},
   .lrs_horizon = 14.7601f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs-1011_8_to=lpo:sp=unary_frequency:erd=off:lsd=10:nwc=0.5:s2agt=16:slsq=on:cond=fast:s2a=on:s2at=2:bd=all:ins=5:av=off
  {.name = "vs-lrs-1011_8", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 0, .lsd = 10, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1,
   .sp = FOF_SP_UNARY_FREQUENCY, .s2a_formula = 1, .s2agt = 16, .erd_off = 1, .cond = 1,
   .rev_pol = 1, .age_depth = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .nwc100 = 50, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.ins = 5, .fde = 1, .updr = 1}, .s2at = 2.0f, .lrs_horizon = 0.921f,
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 8, .goal_tier = -1, .sine = -1},
  //  lrs+21_1_lcm=predicate:kws=precedence:av=off:fsr=off
  {.name = "vs-lrs+21_1c", .select = CNF_SELECT_SPASS_21, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_PRECEDENCE,
   .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .split_entry = 1, .lcm = 1, .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 14.4928f, .fsr = 0, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+1011_4_bsr=unit_only:tgt=ground:plsq=on:plsqr=2,1:lsd=50:bce=on:plsql=on:cond=on:kws=inv_frequency:doe=on:ins=7:av=off
  {.name = "vs-dis+1011_4", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lsd = 50, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .kws = FOF_KWS_INV_FREQUENCY, .bsr = 2, .cond = 1, .bce = 1, .age_depth = 1, .bd_mode = 2,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1, .doe = 1, .bs_off = 1, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.tgt = 1, .ins = 7, .fde = 1, .updr = 1, .erd = 1}, .sq_pos = {.on = 1,
   .layered = 1, .nratio = 2, .ratio = {2u, 1u}}, .fsr = 1, .awr_age = 1, .awr_wt = 4,
   .goal_tier = -1, .sine = -1},
  // dis+1010_1_tgt=full:fde=none:sp=reverse_frequency:rp=on:s2agt=20:slsq=on:s2a=on:sd=1:av=off:ss=on:ssat=axiom:sgt=20
  {.name = "vs-dis+1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .s2a_formula = 1, .s2agt = 20,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 2, .updr = 1, .erd = 1,
   .ss = 2, .sd = 1, .sgt = 20, .st = 1.0f}, .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs-1011_128_sos=on:erd=off:lsd=10:fd=off:nwc=3:cts=off:av=off:fsr=off
  {.name = "vs-lrs-1011_128", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 0, .lsd = 10, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .erd_off = 1, .rev_pol = 1, .age_depth = 1, .fd_mode = 2,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 1,
   .bs_off = 1, .nwc100 = 300, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1},
   .lrs_horizon = 18.6047f, .fsr = 0, .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  // dis+1010_2_to=lpo:fde=none:sp=const_frequency:bce=on:sac=on:cond=on:s2a=on:s2at=1.5:fsr=off
  {.name = "vs-dis+1010_2", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY, .s2a_formula = 1,
   .cond = 1, .bce = 1, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.updr = 1, .erd = 1}, .s2at = 1.5f, .fsr = 0, .awr_age = 1, .awr_wt = 2,
   .goal_tier = -1, .sine = -1},
  // lrs+10_128_bsr=unit_only:fde=none:fs=off:urr=on:br=off:gtgl=2:sd=1:ep=RST:fsr=off:gtg=all:ss=on
  {.name = "vs-lrs+10_128", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .bsr = 2, .urr = 3, .no_br = 1,
   .age_depth = 1, .bd_mode = 2, .ep = 3, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 1, .bs_off = 1, .fs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 1, .gtgl = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 1.0f},
   .lrs_horizon = 28.169f, .fsr = 0, .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  //  dis+1011_93_tgt=ground:lsd=100:nwc=1.2:lftc=20:bs=on:kws=inv_precedence:av=off
  {.name = "vs-dis+1011_93b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lsd = 100, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .kws = FOF_KWS_INV_PRECEDENCE, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 1, .nwc100 = 120, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1,
   .fde = 1, .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 93, .goal_tier = -1,
   .sine = -1},
  //  dis-1011_32_sp=occurrence:nwc=2
  {.name = "vs-dis-1011_32", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .nwc100 = 200, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 32, .goal_tier = -1,
   .sine = -1},
  //  lrs+10_1_sp=occurrence:sd=2:ss=on:ssat=axiom:sgt=32
  {.name = "vs-lrs+10_1e", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1,
   .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sd = 2, .sgt = 32, .st = 1.0f},
   .lrs_horizon = 22.5352f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+1010_4_sos=on:sac=on:sd=1:ss=on
  {.name = "vs-dis+1010_4b", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 1.0f}, .fsr = 1,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1},
  //  dis-1011_10_tgt=ground:plsq=on:lsd=10:nwc=5:s2agt=64:s2a=on:av=off:ss=on:sgt=20
  {.name = "vs-dis-1011_10b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lsd = 10, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1,
   .s2agt = 64, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .drc = 1, .bs_off = 1, .nwc100 = 500, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1, .ss = 1, .sgt = 20,
   .st = 1.0f}, .sq_pos = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 10, .goal_tier = -1,
   .sine = -1},
  //  lrs+10_32_to=lpo:sos=on:urr=on:br=off:slsq=on:doe=on:bd=all
  {.name = "vs-lrs+10_32", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 3, .no_br = 1, .age_depth = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .doe = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 9.6618f,
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1},
  // lrs+11_8_slsqr=4,1:erd=off:lsd=50:s2agt=8:slsqc=3:slsq=on:s2pl=on:sd=2:ep=R:nm=6:av=off:ss=on:sgt=8
  {.name = "vs-lrs+11_8", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 0, .sup = 1, .discount = 0,
   .lsd = 50, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2pl = 1, .s2agt = 8,
   .erd_off = 1, .age_depth = 1, .bd_mode = 2, .ep = 1, .input_eq_resolution = 1, .vq = 1,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .cnf = 4, .nm = 6, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .ss = 1, .sd = 2,
   .sgt = 8, .st = 1.0f}, .lrs_horizon = 16.5289f, .sq_sine = {.on = 1, .ncut = 1, .cut = {3.0f},
   .nratio = 2, .ratio = {4u, 1u}}, .fsr = 1, .awr_age = 1, .awr_wt = 8, .goal_tier = -1,
   .sine = -1},
  // dis+1011_4:1_to=lpo:tgt=full:prc=on:fde=unused:sp=const_frequency:fd=off:slsq=on:cond=fast:st=7:sd=2:ins=1:av=off:ss=on
  {.name = "vs-dis+1011_4:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY, .cond = 1,
   .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 1, .prc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.tgt = 2, .ins = 1, .fde = 2, .updr = 1, .erd = 1, .ss = 1, .sd = 2, .st = 7.0f},
   .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 4, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+1011_7_tgt=ground:plsq=on:prc=on:fde=none:plsqr=13163635,1048576:rp=on:s2agt=16:s2a=on:av=off:gtg=position:proc=on
  {.name = "vs-dis+1011_7", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1,
   .s2agt = 16, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1,
   .prc = 1, .bs_off = 1, .gtg = 5, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1, .updr = 1,
   .erd = 1}, .sq_pos = {.on = 1, .nratio = 2, .ratio = {13163635u, 1048576u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 7, .goal_tier = -1, .sine = -1},
  //  dis+1003_16_to=lpo:prc=on:fde=unused:erd=off:bce=on:nwc=2:cond=fast:doe=on:av=off
  {.name = "vs-dis+1003_16", .select = CNF_SELECT_VAMP_1003, .avatar = 0, .sup = 1, .discount = 1,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .erd_off = 1, .cond = 1, .bce = 1,
   .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1, .prc = 1,
   .doe = 1, .bs_off = 1, .nwc100 = 200, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 2,
   .updr = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 16, .goal_tier = -1, .sine = -1},
  // lrs+1010_64_bsr=unit_only:to=lpo:fde=none:sp=const_max:sos=on:urr=ec_only:br=off:fd=off:rp=on:alpa=true:sac=on:avsq=on:avsqr=8,1:ins=2:fdi=1024:rawr=on
  {.name = "vs-lrs+1010_64", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_MAX,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .bsr = 2, .urr = 1, .no_br = 1, .age_depth = 1, .fd_mode = 2,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .alpa = 1,
   .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.ins = 2, .updr = 1, .erd = 1},
   .lrs_horizon = 7.4349f, .sq_avatar = {.on = 1, .nratio = 2, .ratio = {8u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 64, .goal_tier = -1, .sine = -1},
  // dis+1011_128_plsq=on:prc=on:drc=off:fde=unused:nwc=1:slsqc=1:slsq=on:s2at=5:kws=inv_frequency:av=off:fsr=off
  {.name = "vs-dis+1011_128", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_INV_FREQUENCY,
   .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 2, .prc = 1,
   .bs_off = 1, .nwc100 = 100, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 2, .updr = 1,
   .erd = 1}, .s2at = 5.0f, .sq_pos = {.on = 1}, .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}},
   .fsr = 0, .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1},
  //  lrs-1010_1_sos=on:st=2:sd=3:av=off:ss=on:ssat=axiom
  {.name = "vs-lrs-1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sd = 3,
   .st = 2.0f}, .lrs_horizon = 2.642f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // dis+10_16:1_to=lpo:plsq=on:prc=on:plsqr=32,1:acc=on:urr=ec_only:br=off:avsqc=1:nicw=on:st=2:avsq=on:sd=1:doe=on:avsqr=32,1:ss=on:proc=on
  {.name = "vs-dis+10_16:1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .urr = 1,
   .no_br = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .split_entry = 1, .drc = 1, .prc = 1, .doe = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .acc = 1, .add = 2, .nicw = 1, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 2.0f}, .sq_pos = {.on = 1,
   .nratio = 2, .ratio = {32u, 1u}}, .sq_avatar = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2,
   .ratio = {32u, 1u}}, .fsr = 1, .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  dis+1002_2:1_erd=off:s2agt=20:slsqc=1:slsq=on:s2a=on:sup=off:gsp=on
  {.name = "vs-dis+1002_2:1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 0, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2agt = 20, .erd_off = 1,
   .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.gsp = 1, .fde = 1, .updr = 1}, .sq_sine = {.on = 1, .ncut = 1,
   .cut = {1.0f}}, .fsr = 1, .awr_age = 2, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs-1010_2:1_urr=ec_only:flr=on:ep=RST:ss=on
  {.name = "vs-lrs-1010_2:1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .urr = 1, .rev_pol = 1,
   .age_depth = 1, .bd_mode = 2, .ep = 3, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 1.0f},
   .lrs_horizon = 4.6296f, .fsr = 1, .awr_age = 2, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+10_1_to=lpo:fde=none:sp=reverse_frequency:urr=ec_only:br=off:slsqc=1:slsq=on:bd=all:sup=off
  {.name = "vs-lrs+10_1f", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 0, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .urr = 1,
   .no_br = 1, .age_depth = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.updr = 1, .erd = 1}, .lrs_horizon = 11.6279f,
   .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  dis+10_1024_plsq=on:prc=on:plsqr=64,1:urr=ec_only:br=off:fd=off
  {.name = "vs-dis+10_1024", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .urr = 1, .no_br = 1,
   .age_depth = 1, .fd_mode = 2, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .split_entry = 1, .drc = 1, .prc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .sq_pos = {.on = 1, .nratio = 2, .ratio = {64u, 1u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1024,
   .goal_tier = -1, .sine = -1},
  // lrs+1011_3:1_anc=none:s2agt=8:slsqc=2:slsq=on:newcnf=on:avsq=on:avsqr=6,1:ep=RS:ss=on:ssat=axiom:sgt=32
  {.name = "vs-lrs+1011_3:1b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2agt = 8,
   .age_depth = 1, .bd_mode = 2, .ep = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .anc = 1, .add = 2, .cnf = 5, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sgt = 32, .st = 1.0f},
   .lrs_horizon = 8.5837f, .sq_sine = {.on = 1, .ncut = 1, .cut = {2.0f}}, .sq_avatar = {.on = 1,
   .nratio = 2, .ratio = {6u, 1u}}, .fsr = 1, .awr_age = 3, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  //  dis+11_16:1_sosts=on:sos=on:lcm=reverse:ep=R:av=off
  {.name = "vs-dis+11_16:1", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 0, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
   .age_depth = 1, .bd_mode = 2, .ep = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .lcm = 2, .drc = 1,
   .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .fsr = 1, .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+1011_32_sosts=on:sp=reverse_frequency:sos=on:br=off:fd=off:sac=on:sd=2:ss=on:sgt=16
  {.name = "vs-lrs+1011_32b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .sac = 1, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_ALL, .no_br = 1, .age_depth = 1, .fd_mode = 2, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 2,
   .sgt = 16, .st = 1.0f}, .lrs_horizon = 16.7364f, .fsr = 1, .awr_age = 1, .awr_wt = 32,
   .goal_tier = -1, .sine = -1},
  // dis+1010_6_sfv=off:sims=off:urr=ec_only:nwc=1:flr=on:sac=on:st=4:s2a=on:s2at=1.5:sd=3:fsr=off:ss=on:er=filter
  {.name = "vs-dis+1010_6", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .urr = 1,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 1, .bs_off = 1, .sims_off = 1, .sfv_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .add = 2, .nwc100 = 100, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1,
   .updr = 1, .erd = 1, .ss = 1, .sd = 3, .st = 4.0f}, .s2at = 1.5f, .fsr = 0, .awr_age = 1,
   .awr_wt = 6, .goal_tier = -1, .sine = -1},
  //  lrs-1010_5:4_to=lpo:sp=const_frequency:sos=on:cond=fast:st=2:ss=on:ssat=axiom:sgt=10
  {.name = "vs-lrs-1010_5:4", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .cond = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sgt = 10,
   .st = 2.0f}, .lrs_horizon = 4.4346f, .fsr = 1, .awr_age = 5, .awr_wt = 4, .goal_tier = -1,
   .sine = -1},
  //  dis+22_1_to=lpo:sp=arity:urr=ec_only:br=off:fd=preordered:nwc=1:av=off:fsr=off
  {.name = "vs-dis+22_1", .select = CNF_SELECT_SPASS_22, .avatar = 0, .sup = 1, .discount = 1,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_ARITY, .urr = 1, .no_br = 1, .age_depth = 1,
   .fd_mode = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .drc = 1, .bs_off = 1,
   .nwc100 = 100, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .fsr = 0, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs-1011_1_sos=on:sd=1:ss=on:sgt=64
  {.name = "vs-lrs-1011_1c", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1,
   .sgt = 64, .st = 1.0f}, .lrs_horizon = 6.5359f, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  // dis-2_16_to=lpo:prc=on:drc=off:slsqr=4,1:sp=arity:acc=on:br=off:slsqc=2:flr=on:slsq=on:sac=on:cts=off:s2a=on:s2at=2:doe=on
  {.name = "vs-dis-2_16", .select = CNF_SELECT_VAMP_2, .avatar = 1, .sup = 1, .discount = 1,
   .sac = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_ARITY, .s2a_formula = 1,
   .no_br = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1,
   .drc = 2, .prc = 1, .doe = 1, .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .acc = 1, .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .s2at = 2.0f, .sq_sine = {.on = 1, .ncut = 1, .cut = {2.0f}, .nratio = 2, .ratio = {4u, 1u}},
   .fsr = 1, .awr_age = 1, .awr_wt = 16, .goal_tier = -1, .sine = -1},
  // dis+1011_1_anc=all:tgt=ground:slsqr=2,1:br=off:slsqc=3:slsq=on:s2at=20:slsql=off:fsr=off
  {.name = "vs-dis+1011_1b", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .no_br = 1, .age_depth = 1,
   .bd_mode = 2, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .anc = 3, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1}, .s2at = 20.0f,
   .sq_sine = {.on = 1, .layered = 2, .ncut = 1, .cut = {3.0f}, .nratio = 2, .ratio = {2u, 1u}},
   .fsr = 0, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+10_3_tgt=ground:fde=none:sp=reverse_arity:lcm=predicate:sd=1:av=off:ss=on:sgt=50
  {.name = "vs-lrs+10_3", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_ARITY, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .lcm = 1, .drc = 1, .bs_off = 1, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.tgt = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .sgt = 50, .st = 1.0f},
   .lrs_horizon = 11.0497f, .fsr = 1, .awr_age = 1, .awr_wt = 3, .goal_tier = -1, .sine = -1},
  // dis-1010_5:1_sfv=off:to=lpo:prc=on:sosts=on:sp=const_frequency:sos=on:gs=on:st=8:bd=all:ins=10:av=off:ss=on
  {.name = "vs-dis-1010_5:1", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 1,
   .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_CONST_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
   .gs = 1, .rev_pol = 1, .age_depth = 1, .input_eq_resolution = 1, .vq = 1, .vorder = 2,
   .hyp_assume = 1, .drc = 1, .prc = 1, .bs_off = 1, .sfv_off = 1, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.ins = 10, .fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 8.0f},
   .fsr = 1, .awr_age = 5, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+10_1_st=3:sd=2:ss=on:sgt=8
  {.name = "vs-lrs+10_1g", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 2,
   .sgt = 8, .st = 3.0f}, .lrs_horizon = 39.2157f, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  dis+1002_3:1_urr=ec_only:flr=on:st=5:sd=1:ep=RST:ss=on
  {.name = "vs-dis+1002_3:1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 1,
   .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .urr = 1, .age_depth = 1, .bd_mode = 2,
   .ep = 3, .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1,
   .drc = 1, .bs_off = 1, .flr = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4,
   .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 1, .st = 5.0f},
   .fsr = 1, .awr_age = 3, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs-1010_1_sp=reverse_arity:sos=on:fs=off:sd=2:kws=inv_precedence:ins=10:fsr=off:ss=on:ssat=axiom:sgt=8
  {.name = "vs-lrs-1010_1b", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_REVERSE_ARITY, .kws = FOF_KWS_INV_PRECEDENCE,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1,
   .drc = 1, .bs_off = 1, .fs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.ins = 10, .fde = 1, .updr = 1, .erd = 1, .ss = 2,
   .sd = 2, .sgt = 8, .st = 1.0f}, .lrs_horizon = 21.8579f, .fsr = 0, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  //  dis+1011_1_sos=on:lsd=1:st=1.5:s2a=on:s2at=3:sd=2:ss=on:ssat=axiom
  {.name = "vs-dis+1011_1c", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .lsd = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .s2a_formula = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 2, .sd = 2, .st = 1.5f},
   .s2at = 3.0f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  //  lrs+1002_1_to=lpo:fde=none:sos=on:sac=on:st=2:s2a=on:s2at=2:sd=4:ss=on:ssat=axiom
  {.name = "vs-lrs+1002_1b", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 0,
   .sac = 1, .lrs = 1, .lpo = 1, .lma = 1, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY,
   .sos = FOF_SOS_ACTIVE_AXIOMS, .s2a_formula = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vq = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.updr = 1, .erd = 1, .ss = 2, .sd = 4, .st = 2.0f},
   .s2at = 2.0f, .lrs_horizon = 61.5385f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // dis+10_1_slsqr=4,1:urr=ec_only:br=off:slsqc=2:slsq=on:s2a=on:s2at=2:fsd=on:ins=1:gtg=position
  {.name = "vs-dis+10_1c", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .fsd = 1, .urr = 1, .no_br = 1,
   .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 5, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.ins = 1, .fde = 1, .updr = 1, .erd = 1}, .s2at = 2.0f,
   .sq_sine = {.on = 1, .ncut = 1, .cut = {2.0f}, .nratio = 2, .ratio = {4u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+10_1_sfv=off:plsq=on:fde=none:plsqc=1:sosts=on:sos=on:lma=off:avsql=on:plsqr=10,1:acc=on:avsqc=3:avsq=on:aac=none
  {.name = "vs-dis+10_1d", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1,
   .discount = 1, .lma = 0, .lma_explicit = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL,
   .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .sfv_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .acc = 1,
   .add = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.updr = 1, .erd = 1}, .sq_pos = {.on = 1,
   .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {10u, 1u}}, .sq_avatar = {.on = 1,
   .layered = 1, .ncut = 1, .cut = {3.0f}}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
   .sine = -1},
  // lrs-1010_1_to=lpo:fde=none:sos=on:erd=off:cts=off:sd=1:av=off:ss=on:ssat=axiom
  {.name = "vs-lrs-1010_1c", .select = CNF_SELECT_VAMP_1010, .avatar = 0, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .erd_off = 1,
   .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.updr = 1, .ss = 2, .sd = 1, .st = 1.0f},
   .lrs_horizon = 14.3885f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+1011_32_bce=on:nwc=5:alpa=false:slsq=on:cts=off:aac=none:fsr=off:amm=off:rawr=on
  {.name = "vs-lrs+1011_32c", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .sp = FOF_SP_FREQUENCY, .bce = 1, .age_depth = 1, .bd_mode = 2,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 1, .bs_off = 1,
   .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .alpa = 2, .aac_none = 1, .amm_off = 1, .add = 2,
   .nwc100 = 500, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .lrs_horizon = 3.6832f, .sq_sine = {.on = 1}, .awr_age = 1, .awr_wt = 32, .goal_tier = -1,
   .sine = -1},
  // dis+1011_1024_slsqr=1,128:br=off:gs=on:slsqc=1:slsq=on:s2at=5:sd=3:slsql=off:ss=on:sgt=10
  {.name = "vs-dis+1011_1024", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .gs = 1, .no_br = 1, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sd = 3, .sgt = 10,
   .st = 1.0f}, .s2at = 5.0f, .sq_sine = {.on = 1, .layered = 2, .ncut = 1, .cut = {1.0f},
   .nratio = 2, .ratio = {1u, 128u}}, .fsr = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1,
   .sine = -1},
  // lrs+2_1_kws=precedence
  {.name = "vs-lrs+2_1", .select = CNF_SELECT_VAMP_2, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_PRECEDENCE, .age_depth = 1, .bd_mode = 2,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .lrs_horizon = 1.6906f, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+11_1_anc=all_dependent:bsr=unit_only:plsq=on:fde=unused:plsqr=32,1:gs=on:kmz=on:newcnf=on:st=1.2:gtgl=3:sd=3:kws=precedence:gtg=exists_top:fdi=4:ss=on:sgt=10
  {.name = "vs-lrs+11_1", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_PRECEDENCE, .bsr = 2, .gs = 1, .age_depth = 1,
   .bd_mode = 2, .input_eq_resolution = 1, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .anc = 2, .add = 2, .kmz = 1, .gtg = 2, .gtgl = 3, .cnf = 5, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 2, .updr = 1, .erd = 1, .ss = 1, .sd = 3, .sgt = 10,
   .st = 1.2f}, .lrs_horizon = 3.5461f, .sq_pos = {.on = 1, .nratio = 2, .ratio = {32u, 1u}},
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs+1002_1_sos=on:erd=off:sac=on:st=6:sd=4:aac=none:sup=off:ss=on:sgt=16
  {.name = "vs-lrs+1002_1c", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 0, .discount = 0,
   .sac = 1, .lrs = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .erd_off = 1,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vorder = 2, .hyp_assume = 1,
   .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .aac_none = 1, .add = 2, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .ss = 1, .sd = 4, .sgt = 16, .st = 6.0f}, .lrs_horizon = 5.8394f,
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // ott+10_1_tgt=ground:av=off
  {.name = "vs-ott+10_1c", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 0, .sup = 1,
   .discount = 0, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2, .vorder = 2,
   .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1, .bs_off = 1,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.tgt = 1, .fde = 1, .updr = 1, .erd = 1},
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
};

// The same for typed arithmetic. TPTP_TFA_SLOTS and TPTP_TFA_LARGE_SLOTS run them.
static const FofPpCfg TPTP_VT_LANES[] = {
  // dis+11_1_to=lpo:plsq=on:si=on:slsqr=1,2:norm_ineq=on:slsq=on:doe=on:fsr=off
  {.name = "vt-dis+11_1", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 1, .sup = 1, .discount = 1,
   .lpo = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1,
   .split_entry = 1, .drc = 1, .doe = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .add = 2, .norm_ineq = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1,
   .erd = 1}, .sq_pos = {.on = 1}, .sq_sine = {.on = 1, .nratio = 2, .ratio = {1u, 2u}},
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+10_3_to=lpo:thi=strong:si=on:slsqr=1,4:uwa=off:s2agt=20:slsqc=1:slsq=on:slsql=off:asg=cautious:gtg=all:ss=on:sgt=16
  {.name = "vt-dis+10_3", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 1,
   .lpo = 1, .sp = FOF_SP_FREQUENCY, .s2agt = 20, .age_depth = 1, .bd_mode = 2,
   .input_eq_resolution = 1, .vorder = 2, .hyp_assume = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 1, .thi = 2,
   .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .sgt = 16,
   .st = 1.0f}, .sq_sine = {.on = 1, .layered = 2, .ncut = 1, .cut = {1.0f}, .nratio = 2,
   .ratio = {1u, 4u}}, .fsr = 1, .awr_age = 1, .awr_wt = 3, .goal_tier = -1, .sine = -1},
  // lrs+1011_16:1_to=kbo:sas=z3:si=on:sosts=on:sos=theory:erd=off:urr=full:doe=on
  {.name = "vt-lrs+1011_16:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_THEORY_ALL, .urr = 2,
   .erd_off = 1, .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .split_entry = 1, .drc = 1, .doe = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .smt = 2, .cnf = 4, .nm = 8, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1}, .lrs_horizon = 1007.874f, .fsr = 1, .awr_age = 16, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  // dis+1010_1_to=kbo:si=on:doe=on:nm=0:gtg=exists_sym:ss=on:ev=cautious
  {.name = "vt-dis+1010_1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 1,
   .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .vorder = 2,
   .hyp_assume = 1, .split_entry = 1, .drc = 1, .doe = 1, .bs_off = 1, .vavatar = 1,
   .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 4, .ev = 2, .cnf = 4, .nm = 0, .max_lits = 255,
   .vpp = {.fde = 1, .updr = 1, .erd = 1, .ss = 1, .st = 1.0f}, .fsr = 1, .awr_age = 1,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // ott+1010_3:1_to=kbo:sas=z3:thi=overlap:si=on:urr=on:tha=off:s2agt=32:s2a=on:bs=on:doe=on:canc=cautious:fsr=off
  {.name = "vt-ott+1010_3:1", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1,
   .discount = 0, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2agt = 32, .urr = 3, .age_depth = 1,
   .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .split_entry = 1, .drc = 1,
   .doe = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .thi = 4, .smt = 2, .tha = 1,
   .canc = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .awr_age = 3, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+1011_1_prc=on:drc=off:si=on:sac=on:canc=force
  {.name = "vt-dis+1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .sac = 1, .sp = FOF_SP_FREQUENCY, .age_depth = 1, .bd_mode = 2, .vorder = 2,
   .hyp_assume = 1, .drc = 2, .prc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .add = 2, .canc = 1, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1,
   .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // ott+21_1_to=kbo:tgt=full:sas=z3:si=on:tha=off:kws=inv_frequency:nm=0:gtg=exists_all
  {.name = "vt-ott+21_1", .select = CNF_SELECT_SPASS_21, .avatar = 1, .sup = 1, .discount = 0,
   .sp = FOF_SP_FREQUENCY, .kws = FOF_KWS_INV_FREQUENCY, .age_depth = 1, .bd_mode = 2,
   .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1, .drc = 1,
   .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .gtg = 3, .smt = 2,
   .tha = 1, .cnf = 4, .nm = 0, .max_lits = 255, .vpp = {.tgt = 2, .fde = 1, .updr = 1, .erd = 1},
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // lrs-1011_1_to=lpo:thi=overlap:fde=none:si=on:lcm=predicate:uwa=func_ext:slsq=on:cond=fast:thitd=on:nm=30:gtg=all:tac=axiom
  {.name = "vt-lrs-1011_1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .cond = 1, .rev_pol = 1,
   .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .lcm = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1,
   .add = 2, .gtg = 1, .thi = 4, .cnf = 4, .nm = 30, .max_lits = 255, .vpp = {.updr = 1,
   .erd = 1}, .lrs_horizon = 163.2653f, .sq_sine = {.on = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1},
  // lrs+10_1_to=lpo:si=on:sos=on:urr=on:gtg=exists_top
  {.name = "vt-lrs+10_1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 3,
   .age_depth = 1, .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
   .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2,
   .gtg = 2, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1},
   .lrs_horizon = 208.4691f, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // ott+1011_4:1_to=lpo:si=on:s2a=on:s2at=2
  {.name = "vt-ott+1011_4:1", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 0, .lpo = 1, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .age_depth = 1,
   .bd_mode = 2, .vorder = 2, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .split_entry = 1,
   .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1, .vav_fsr = 1, .add = 2, .cnf = 4, .nm = 8,
   .max_lits = 255, .vpp = {.fde = 1, .updr = 1, .erd = 1}, .s2at = 2.0f, .fsr = 1, .awr_age = 4,
   .awr_wt = 1, .goal_tier = -1, .sine = -1},
  // dis+10_1_si=on:s2a=on:gtg=exists_all
  {.name = "vt-dis+10_1", .select = CNF_SELECT_VAMP_10_BEST, .avatar = 1, .sup = 1, .discount = 1,
   .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .age_depth = 1, .bd_mode = 2, .vorder = 2,
   .hyp_assume = 1, .split_entry = 1, .drc = 1, .bs_off = 1, .vavatar = 1, .vav_queue = 1,
   .vav_fsr = 1, .add = 2, .gtg = 3, .cnf = 4, .nm = 8, .max_lits = 255, .vpp = {.fde = 1,
   .updr = 1, .erd = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1},
};

// Lanes and slots, in seconds of a 15 s wall, that tools/casc/fit_slots.c fitted to runs of each
// lane alone (docs/ATP/casc_strategy.md).
typedef struct {
  const char *lane;
  float       sec;
} TptpSlot;

typedef struct {
  const TptpSlot *v;
  size_t          n;
} TptpSlots;

#define TPTP_SLOTS(a) ((TptpSlots){(a), sizeof(a) / sizeof((a)[0])})

// Five more lanes under the learned clause priority, after vamp-x-tgt-net's slot on every FOF
// input outside EPR (docs/ATP/clause_net.md).
#define TPTP_UNDER_NET(lane) {lane ",net=1,awr=1:10,avsq=0,plsq=0,thsq=0,gusq=0,lrs=0", 0.60f}
#define TPTP_MORE_NET_SLOTS \
  TPTP_UNDER_NET("vamp-pre0"), TPTP_UNDER_NET("vamp-lpo-n10"), TPTP_UNDER_NET("vs-ott+1002_10"), \
  TPTP_UNDER_NET("vt-ott+1011_4:1"), TPTP_UNDER_NET("vc-dis+1011_93")

// All the clausal lanes of FOF inputs below 512 clauses.
static const TptpSlot TPTP_SMALL_SLOTS[] = {
  {"vamp-x-urrs2a", 0.08f}, {"vs-lrs+10_16:1", 0.25f}, {"vs-lrs-1010_1c", 0.03f},
  {"vc-lrs+34_16:1", 0.05f}, {"vc-dis+1010_3", 0.12f}, {"vs-dis-1010_1", 0.18f}, {"herbrand", 0.15f},
  {"vs-dis-1011_10b", 0.05f}, {"vamp-s-n10w", 0.25f}, {"vamp-sx-s10", 0.05f},
  {"sup-sine-rev", 0.12f}, {"vs-dis-1011_1", 0.25f}, {"vs-lrs-1011_1c", 0.03f},
  {"vs-lrs+1002_1", 0.12f}, {"vs-dis+1011_93b", 0.18f}, {"vs-lrs+2_64", 0.08f},
  {"vs-lrs+11_1", 0.08f}, {"focus-active", 0.12f}, {"vs-dis+1010_1024", 0.12f},
  {"vs-dis+10_3:10", 0.03f}, {"vs-dis+1011_1024", 0.03f}, {"vs-lrs-1011_1", 0.12f},
  {"vamp-sx-lrsrev", 0.05f}, {"vs-ott+1002_10", 2.00f}, {"vs-dis-1011_128", 0.03f},
  {"vs-dis+10_1b", 0.08f}, {"vs-lrs+1002_16:1", 0.03f}, {"vs-lrs+1011_8:1", 0.08f},
  {"vamp-sos", 0.05f}, {"vs-lrs+1011_3:1", 0.08f}, {"focus-wide", 0.03f}, {"vamp-x-tgt-net", 3.00f},
  TPTP_MORE_NET_SLOTS,
  {"vs-lrs+1002_1c", 0.35f}, {"vs-dis+10_1d", 0.03f}, {"vamp-sx-thf", 0.12f},
  {"vamp-s-urr", 0.05f}, {"vs-dis+10_1c", 0.03f}, {"vs-lrs+4_1", 0.03f}, {"focus-near", 0.08f},
  {"vs-lrs+11_128", 0.08f}, {"vamp-sos-sac", 0.35f}, {"vs-lrs+10_1", 0.50f},
  {"vs-lrs+1011_32c", 0.08f}, {"vs-dis+1011_12:1", 0.05f}, {"vs-ott+10_1", 0.70f},
  {"vs-dis+1011_32", 0.08f}, {"vs-dis+1010_3", 0.50f}, {"vs-lrs+34_16:1", 0.12f},
  {"focus-order", 0.18f}, {"vamp-lpo-av", 0.18f}, {"vc-dis-1010_2:3", 0.70f},
  {"focus-arity", 0.25f}, {"vs-ott+1010_1", 0.35f}, {"focus-sos", 0.25f}, {"vs-lrs+2_1", 1.00f},
  {"focus-prune", 0.70f},
};


// Before the clausal phases of larger FOF inputs.
static const TptpSlot TPTP_LARGE_SLOTS[] = {
  {"vc-dis-1010_1", 0.03f}, {"vs-lrs+10_1b", 0.05f}, {"vs-dis-1010_1", 0.08f},
  {"vs-lrs+10_3", 0.12f}, {"vamp-x-urrs2a", 0.25f}, {"vs-ott+10_1b", 0.03f},
  {"vs-lrs-1010_1", 0.05f}, {"vamp-x-tgt-net", 2.00f}, TPTP_MORE_NET_SLOTS, {"sup-sine-rev", 0.12f},
  {"vs-lrs-1010_1b", 0.70f}, {"vs-lrs+10_1", 0.50f}, {"vamp-sx-thf", 0.25f}, {"vs-lrs-1011_1b", 0.03f},
  {"vs-dis+1010_6", 0.08f}, {"vs-ott+10_1", 0.50f}, {"vs-lrs+1002_16:1", 1.00f},
  {"vamp-sx-sos", 0.25f}, {"vs-lrs-1010_5:4", 0.18f}, {"vs-lrs+1002_1", 1.00f},
};

// The first lanes on typed arithmetic, up to 2000 clauses and above. A lane loads the problem
// again when it wants other theory axioms, so those that want the same stand together.
static const TptpSlot TPTP_TFA_SLOTS[] = {
  {"vamp-urr", 0.04f}, {"vt-lrs+1011_16:1", 0.05f}, {"vt-dis+1010_1", 0.25f},
  {"vt-dis+11_1", 0.05f}, {"vt-dis+1011_1", 0.04f}, {"vt-ott+1010_3:1", 0.08f},
  {"vamp-n10,tha=1", 0.04f}, {"vamp-lpo-n10,tha=1", 0.05f}, {"sup-sine-rev", 0.12f},
  {"vamp-n10w", 0.04f}, {"vamp-pre0", 0.08f}, {"vt-ott+21_1", 0.25f}, {"vt-lrs-1011_1", 0.04f},
  {"vt-lrs+10_1", 0.25f}, {"vt-dis+10_3", 0.35f}, {"vt-ott+1011_4:1", 0.25f},
  {"vs-lrs+1002_16:1", 0.12f}, {"vs-ott+10_1", 0.12f}, {"vamp-lpo-sac", 0.18f},
};
static const TptpSlot TPTP_TFA_LARGE_SLOTS[] = {
  {"vt-dis+10_3", 0.25f}, {"vt-dis+11_1", 1.00f}, {"vt-dis+1010_1", 0.25f}, {"vt-dis+10_1", 0.50f},
};

// Right after the model search's first probe, up to 2000 clauses outside EPR: a saturation
// without splitting, whose median finite saturation takes 3 ms, and on FOF inputs the lane
// under the learned clause priority (docs/ATP/clause_net.md). That lane has a longer slot in
// both FOF tables, and one after the model search where the input has no table.
static const TptpSlot TPTP_OPEN_SLOTS[] = {{"vs-ott+10_1c", 0.05f}, {"vamp-x-tgt-net", 0.25f}};
static const TptpSlot TPTP_NET_SLOTS[] = {{"vamp-x-tgt-net", 3.00f}, TPTP_MORE_NET_SLOTS};

// All the clausal lanes of CNF inputs outside EPR: up to 64 clauses, up to 512, and above.
static const TptpSlot TPTP_CNF_SMALL_SLOTS[] = {
  {"vamp-lrg", 0.12f}, {"vs-lrs+0_1", 0.05f}, {"vs-ott+10_1b", 0.12f}, {"vs-dis+21_1024", 0.05f},
  {"vc-dis+1010_3", 0.12f}, {"vs-lrs+1010_4", 0.05f}, {"vs-ott+1002_1", 0.08f},
  {"vs-dis+11_5", 0.08f}, {"vc-ott+10_1", 0.05f}, {"cnf-support", 0.04f}, {"vs-lrs-34_4", 0.04f},
  {"herbrand", 0.15f},
  {"vamp-x-urrs2a", 0.04f}, {"vs-lrs+10_4", 0.25f}, {"cnf-reverse", 0.70f},
  {"vs-dis+10_2:3", 0.05f}, {"vs-dis+3_3", 0.05f}, {"cnf-ground", 0.12f}, {"cnf-target", 0.70f},
  {"vs-dis+1011_2:3", 0.35f}, {"vamp-lpo-n10", 0.18f}, {"vs-lrs-1011_3", 0.25f}, {"cnf-age", 0.70f},
  {"sup-lpo-sos", 0.35f}, {"vamp-lpo-rev", 0.35f}, {"cnf-unit", 0.50f}, {"cnf-ext", 1.40f},
  {"vs-lrs+10_2", 1.40f}, {"vs-lrs+10_7", 2.00f}, {"vs-lrs+3_11:1", 0.08f},
  {"vs-lrs+1011_1", 0.12f}, {"vs-lrs+21_16:1", 0.08f}, {"vs-lrs-1011_7:8", 0.12f},
  {"vs-dis-1003_64", 0.50f}, {"vs-lrs+10_1c", 0.08f}, {"vs-lrs+10_1d", 0.04f},
  {"sup-newcnf", 0.04f},
};

static const TptpSlot TPTP_CNF_SLOTS[] = {
  {"vs-dis+21_1024", 0.04f}, {"vs-lrs+21_1b", 0.12f}, {"vamp-x-lpo-nwc", 0.04f},
  {"vamp-lrg", 0.18f}, {"vs-lrs-1011_8", 0.08f}, {"vamp-sos-sac", 0.08f}, {"vs-lrs+21_1c", 0.04f},
  {"vc-dis+1010_3", 0.12f}, {"vs-dis+1011_4", 0.35f}, {"vc-dis-1010_1", 0.04f},
  {"sup-sine-rev", 0.12f}, {"vs-dis+1010_1", 0.04f}, {"vc-lrs+1010_4", 0.05f},
  {"vs-lrs-1011_128", 0.05f}, {"vamp-s-n10w", 0.12f}, {"vs-lrs-34_4", 0.05f}, {"vs-dis+3_3", 0.25f},
  {"vc-ott+10_1", 0.05f}, {"herbrand", 0.15f}, {"cnf-ext", 0.70f}, {"vamp-lpo-sac", 0.04f},
  {"vs-dis+1010_2", 0.04f},
  {"vs-lrs+10_128", 0.04f}, {"cnf-ground", 0.05f}, {"vs-lrs+1011_1", 0.05f},
  {"vs-dis+1011_93b", 0.70f}, {"vs-lrs-1011_7:8", 0.70f}, {"cnf-reverse", 0.25f},
  {"vs-lrs+21_16:1", 0.25f}, {"cnf-queue", 0.70f}, {"vamp-s-urr", 0.18f}, {"vs-ott+10_1b", 0.18f},
  {"vamp-sx-sossac", 0.05f}, {"cnf-goal", 0.70f}, {"vamp-lpo", 0.25f}, {"vs-dis-1011_32", 1.40f},
  {"vs-lrs-1011_3", 0.35f}, {"vamp-x-tgt", 1.00f}, {"vc-dis+1011_93", 0.35f},
  {"vs-lrs+10_1e", 0.50f}, {"vs-dis+1010_4b", 0.08f}, {"vs-dis-1011_10b", 0.08f},
  {"sup-sine-rev-sos", 0.08f}, {"vs-lrs+10_32", 0.04f}, {"vs-lrs+11_8", 0.04f},
  {"vc-lrs-1002_1", 0.04f}, {"vamp-n10w", 0.08f}, {"vs-dis+1011_4:1", 0.12f},
  {"vs-dis+1011_7", 0.25f}, {"vs-dis+1003_16", 0.04f},
};

static const TptpSlot TPTP_CNF_LARGE_SLOTS[] = {
  {"vamp-sos-sac", 0.08f}, {"vamp-lrg", 0.35f}, {"vs-lrs+1010_64", 0.08f}, {"vs-lrs+21_1b", 0.12f},
  {"vs-dis+1011_128", 0.18f}, {"vs-lrs+10_1e", 0.12f}, {"vs-lrs-1010_1", 0.08f},
  {"vamp-lpo-sac", 0.04f}, {"vs-dis+10_16:1", 0.50f}, {"vs-dis+1002_2:1", 0.12f},
  {"vc-lrs+10_3", 0.08f}, {"vs-lrs-1010_2:1", 0.08f}, {"vs-dis+1011_93b", 0.08f},
  {"vc-dis+1010_3", 0.70f}, {"vs-lrs+10_1c", 0.25f}, {"vamp-sat", 0.04f}, {"vs-dis+1003_16", 0.04f},
  {"cnf-positive", 0.04f}, {"vs-lrs+10_1f", 0.04f}, {"vs-dis+10_1024", 0.25f},
  {"vs-lrs+1011_3:1b", 0.05f}, {"vs-dis+11_16:1", 0.05f}, {"vs-lrs+1011_32b", 0.05f},
  {"vamp-sos", 0.35f}, {"vs-dis+1010_6", 0.08f}, {"vs-lrs+1011_1", 0.25f},
  {"vs-lrs-1010_5:4", 0.25f}, {"cnf-ground", 0.25f}, {"vs-lrs-1011_128", 0.12f},
  {"vs-lrs+10_32", 0.12f}, {"vamp-n10", 0.12f}, {"vs-dis+22_1", 0.12f}, {"vs-lrs-1011_1c", 0.35f},
  {"vs-dis-2_16", 0.50f}, {"vs-ott+10_1b", 0.35f}, {"cnf-ext", 0.18f}, {"vamp-sx-sossac", 0.18f},
  {"vs-dis+1011_1b", 0.18f}, {"vamp-s-sos", 0.25f}, {"vs-lrs+10_3", 0.70f},
  {"vs-dis-1010_5:1", 0.35f}, {"vamp-sx-sos", 0.04f}, {"vs-dis-1011_10b", 1.00f},
  {"vs-lrs+10_1g", 1.40f}, {"vs-dis+1002_3:1", 0.04f}, {"vs-lrs-1010_1b", 0.18f},
  {"vs-dis+1011_1c", 0.25f}, {"vs-lrs+1002_1b", 0.04f},
};


// Two of Vampire's casc strategies for TFA problems, run after FOF_SUP_VAMP
// on the first load.  Vampire's runs add z3 (sas=z3), which the engine
// lacks; without it, alone, the first proves ITP359_1 in 0.08 s and the
// second SWW577_2 in 0.45 s, which no lane of the TFA portfolio proves at 15 s.
static const FofPpCfg TPTP_TFA_VCASC_LANES[] = {
  // dis+1002_1_to=kbo:tgt=ground:sas=z3:si=on:spb=units:tha=off:kws=precedence:nm=0:rtra=on
  {.name = "vc-tfa-dis+1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_UNITS, .kws = FOF_KWS_PRECEDENCE,
   .der = 1, .age_depth = 1, .bd_mode = 2, .unfold_defs = 1, .tgt = 1, .drc = 1, .bs_off = 1,
   .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.25},
  // dis+1010_16_to=lpo:thi=strong:sas=z3:si=on:nwc=5:gtgl=2:rtra=on:gtg=exists_sym
  {.name = "vc-tfa-dis+1010_16", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1,
   .discount = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .der = 1, .age_depth = 1, .bd_mode = 2,
   .nwc100 = 500, .unfold_defs = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 16,
   .goal_tier = -1, .sine = -1, .share = 0.75},
};

// Entries of Vampire's 2025 unit equality schedule (getCasc2025Schedule,
// CASC/Schedules.cpp:5228+N for entry N). Entries 21 and 43 set fdi
// explicitly. Entries 40-43 use partial redundancy or split LRS.
//   0   lrs+10_1:1_sil=4000:st=3.0:i=102:sd=2:ss=axioms:sgt=8
//   33  lrs+10_1:1_sil=2000:sp=occurrence:st=1.5:i=825:sd=4:ss=axioms:sgt=20
//   18  lrs+11_1:3_sil=4000:lcm=reverse:urr=on:nwc=1.0:sac=on:st=2.0:s2a=on:i=1417:s2at=3.0:ss=axioms:anc=all:fgj=on
//   9   lrs+10_1:2_to=lpo:sil=32000:sp=reverse_frequency:fd=preordered:i=148:spb=goal:sims=off:lftc=80
//   20  lrs+10_3:4_to=lpo:sil=256000:tgt=ground:sp=reverse_frequency:fd=preordered:i=379:gtgl=3:bd=preordered:gtg=exists_sym:sos=on
//   21  ott+1666_2:3_to=lpo:sil=16000:fde=unused:sp=reverse_frequency:bce=on:i=388:bs=on:bd=all:fdi=128:drc=off:s2pl=on:ins=25:flr=on:slsq=on:nm=70:avsq=on:avsqc=1:avsqr=1,16
//   23  lrs+10_1:1_sil=2000:sos=on:rnwc=on:nwc=0.5:br=off:i=402:ep=RSTC:gsp=on:ss=included:sgt=16:urr=on
//   28  lrs+10_1:4_sil=16000:tgt=full:drc=off:sp=unary_frequency:kmz=on:i=14198:kws=precedence:fgj=on:fsr=off:bd=preordered:lwlo=on:lrd=on:ss=included:sgt=8
//   1   lrs+10_4:1_sil=4000:urr=on:s2agt=8:br=off:i=116:bd=all:erd=off:s2a=on
//   19  ott+10_1:20_sil=2000:tgt=full:spb=intro:fd=preordered:rp=on:i=765:kws=inv_arity_squared:drc=off:ss=axioms:sgt=80:lftc=40:br=off
//   31  lrs-1011_1:64_sil=64000:tgt=full:fde=none:spb=goal:nwc=1.0:i=2401:kws=inv_precedence:bd=preordered:doe=on:drc=off:cond=on:irw=on:av=off
//   34  lrs+10_1:3_sil=32000:tgt=full:fde=none:spb=goal_then_units:nwc=0.68:i=3813:bd=preordered:gtg=all:s2at=1.5:s2a=on:fgj=on:drc=off
//   35  dis+10_1:3_sil=8000:sos=all:fs=off:i=844:fgj=on:fsr=off:s2a=on:s2at=3.0
//   40  dis+10_1:1024_slsqr=8,1:sil=32000:tgt=ground:sp=unary_first:spb=non_intro:slsqc=2:slsq=on:i=1182:bs=on:kws=inv_precedence:slsql=off:prc=on
//   41  ott+10_1:32_slsqr=17,16:sil=4000:tgt=full:prc=on:sp=reverse_frequency:spb=goal:slsqc=3:slsq=on:i=2384:kws=inv_precedence:fgj=on:bd=preordered:kmz=on
//   42  lrs+10_1:50_to=lpo:sil=16000:fde=unused:fdtod=off:sp=const_min:spb=goal:fd=preordered:i=6107:bd=all:ins=10:drc=off:slsq=on:slsqc=4:s2at=6.0:gs=on:lma=off
//   43  lrs+10_1:4_slsqr=587883,524288:to=lpo:sil=256000:tgt=ground:drc=ordering:slsqc=5:slsq=on:i=1550:fdi=1024
//   45  lrs+10_1:13_to=lpo:sil=64000:drc=off:fde=none:sp=reverse_arity:i=3540:fgj=on:bd=preordered:fsr=off
//   7   dis+10_1:1024_slsqr=13,1:to=kbo:sil=64000:tgt=ground:sims=off:s2agt=8:slsqc=1:slsq=on:i=609:s2at=1.5:bd=preordered:ins=1:av=off:cts=off:ss=included:sd=20:rawr=on:doe=on
//   12  dis+10_1:6_to=lpo:sil=64000:tgt=full:fde=none:sp=arity:nwc=1.2:i=643:gtgl=4:ins=7:av=off:gtg=exists_sym:bs=unit_only:bd=all
//   16  dis+1002_1:2_to=kbo:sil=2000:tgt=ground:fde=unused:sp=reverse_frequency:spb=goal:nwc=3.0:kmz=on:i=1353:kws=inv_precedence:bd=preordered
//   24  lrs+10_1:2_to=lpo:sil=8000:fde=none:sp=const_frequency:spb=goal:fd=preordered:nwc=1.0:i=599:bd=preordered:drc=off
//   30  lrs+11_1:12_to=lpo:sil=16000:tgt=ground:drc=off:sp=unary_frequency:nwc=3.0:i=5937:bd=preordered:doe=on
//   36  lrs+10_1:28_sil=2000:tgt=full:drc=ordering:i=1733
// 9, 20, 21 and 23 are Vampire's short opening slices, and 31, 19, 1, 45
// and 35 follow them, each in a slot of 0.1 to 0.3 s: alone, each proves in
// well under a second problems that only Vampire proved, which its whole
// schedule reaches in short slices. 28, a limited resource strategy, proves
// most of what Vampire proves and the completion steps miss.
// 7, 12, 16, 24, 30 and 36 come last in the opening, in Vampire's order: each
// proves in under 0.3 s problems that only Vampire proved.
static const FofPpCfg TPTP_UEQ_V25_00 = {
  .name = "ueq-v25-00", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
  .lrs = 1, .lrs_horizon = 39.2157f, .sp = FOF_SP_FREQUENCY, .der = 1, .age_depth = 1,
  .bd_mode = 2, .unfold_defs = 1, .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1,
  .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1, .vpp = {.ss = 1, .sd = 2, .sgt = 8, .st = 3.0f},
  .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_33 = {
  .name = "ueq-v25-33", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
  .lrs = 1, .lrs_horizon = 2.4242f, .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .sp = FOF_SP_OCCURRENCE, .der = 1, .age_depth = 1, .bd_mode = 2, .unfold_defs = 1,
  .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
  .drc = 1, .bs_off = 1, .vpp = {.ss = 1, .sd = 4, .sgt = 20, .st = 1.5f},
  .fsr = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_18 = {
  .name = "ueq-v25-18", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 1, .sac = 1, .sup = 1,
  .lrs = 1, .lrs_horizon = 2.8229f, .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2at = 3.0f, .urr = 3, .der = 1, .age_depth = 1,
  .bd_mode = 2, .fgj = 1, .nwc100 = 100, .unfold_defs = 1, .input_eq_resolution = 1, .vorder = 1,
  .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .lcm = 2, .drc = 1, .bs_off = 1, .vavatar = 1,
  .anc = 3, .vpp = {.ss = 1, .st = 2.0f}, .fsr = 1, .awr_age = 1, .awr_wt = 3, .goal_tier = -1,
  .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_09 = {
  .name = "ueq-v25-09", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 216.2162f, .lpo = 1, .lftc = 80, .lftc_explicit = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
  .spb = FOF_SPB_GOAL, .der = 1, .age_depth = 1, .fd_mode = 1, .bd_mode = 2, .unfold_defs = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1,
  .sims_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_20 = {
  .name = "ueq-v25-20", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 675.4617f, .lpo = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .der = 1,
  .age_depth = 1, .fd_mode = 1, .bd_mode = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1,
  .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1, .gtg = 4, .gtgl = 3, .vpp = {.tgt = 1},
  .fsr = 1, .awr_age = 3, .awr_wt = 4, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_21 = {
  .name = "ueq-v25-21", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
  .lpo = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .s2pl = 1, .der = 1, .bce = 1, .age_depth = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2, .flr = 1, .cnf = 2,
  .nm = 70, .fdi = 128, .vpp = {.ins = 25, .fde = 2}, .sq_sine = {.on = 1},
  .sq_avatar = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {1u, 16u}}, .fsr = 1,
  .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_23 = {
  .name = "ueq-v25-23", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 4.9751f, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 3, .der = 1, .no_br = 1,
  .age_depth = 1, .bd_mode = 2, .ep = 4, .nwc100 = 50, .rnwc = 1, .unfold_defs = 1, .input_eq_resolution = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1,
  .vpp = {.gsp = 1, .ss = 2, .sgt = 16, .st = 1.0f}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
  .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_28 = {
  .name = "ueq-v25-28", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 1.1269f, .lrs_joint = 2, .lrs_weight_only = 1, .lrs_admission = 1, .lrs_retroactive = 1,
  .lftc = 5, .lftc_explicit = 1,
  .sp = FOF_SP_UNARY_FREQUENCY, .kws = FOF_KWS_PRECEDENCE, .der = 1, .age_depth = 1, .bd_mode = 1,
  .fgj = 1, .unfold_defs = 1, .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1,
  .otter_fd = 2, .drc = 2, .bs_off = 1, .kmz = 1, .vpp = {.tgt = 2, .ss = 2, .sgt = 8, .st = 1.0f},
  .fsr = 0, .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_01 = {
  .name = "ueq-v25-01", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 34.4828f, .sp = FOF_SP_FREQUENCY, .s2a_formula = 1, .s2agt = 8, .urr = 3, .erd_off = 1,
  .no_br = 1, .age_depth = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2,
  .otter_fsr = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 4, .awr_wt = 1, .goal_tier = -1,
  .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_19 = {
  .name = "ueq-v25-19", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_INTRO, .kws = FOF_KWS_INV_ARITY_SQUARED, .der = 1,
  .no_br = 1, .age_depth = 1, .fd_mode = 1, .bd_mode = 2, .unfold_defs = 1,
  .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2,
  .bs_off = 1, .vpp = {.tgt = 2, .ss = 1, .sgt = 80, .st = 1.0f}, .fsr = 1, .awr_age = 1,
  .awr_wt = 20, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_31 = {
  .name = "ueq-v25-31", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 0, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 26.6556f, .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL, .kws = FOF_KWS_INV_PRECEDENCE, .irw = 1,
  .der = 1, .cond = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 1, .nwc100 = 100, .vorder = 1,
  .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2, .doe = 1, .bs_off = 1,
  .vpp = {.tgt = 2, .updr = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 64, .goal_tier = -1, .sine = -1,
  .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_34 = {
  .name = "ueq-v25-34", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
  .lrs = 1, .lrs_horizon = 8.3923f, .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL_THEN_UNITS, .s2a_formula = 1, .s2at = 1.5f,
  .der = 1, .age_depth = 1, .bd_mode = 1, .fgj = 1, .nwc100 = 68, .vorder = 1, .hyp_assume = 1,
  .otter_fd = 2, .otter_fsr = 1, .drc = 2, .bs_off = 1, .gtg = FOF_GTG_ALL,
  .vpp = {.tgt = 2, .updr = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 3,
  .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_35 = {
  .name = "ueq-v25-35", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 1,
  .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL, .s2a_formula = 1, .der = 1, .age_depth = 1,
  .bd_mode = 2, .fgj = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .drc = 1, .bs_off = 1,
  .fs_off = 1, .vavatar = 1, .s2at = 3.0f, .fsr = 0, .awr_age = 1, .awr_wt = 3, .goal_tier = -1,
  .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_40 = {
  .name = "ueq-v25-40", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 1,
  .sp = FOF_SP_UNARY_FIRST, .spb = FOF_SPB_NON_INTRO, .kws = FOF_KWS_INV_PRECEDENCE, .der = 1,
  .age_depth = 1, .bd_mode = 2, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .prc = 1, .drc = 1,
  .vavatar = 1, .vpp = {.tgt = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1,
  .sq_sine = {.on = 1, .ncut = 1, .cut = {2.0f}, .layered = 2, .nratio = 2, .ratio = {8u, 1u}},
  .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_41 = {
  .name = "ueq-v25-41", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .sp = FOF_SP_REVERSE_FREQUENCY, .spb = FOF_SPB_GOAL, .kws = FOF_KWS_INV_PRECEDENCE, .kmz = 1,
  .der = 1, .age_depth = 1, .bd_mode = 1, .fgj = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1,
  .prc = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1, .vpp = {.tgt = 2}, .fsr = 1,
  .sq_sine = {.on = 1, .ncut = 1, .cut = {3.0f}, .nratio = 2, .ratio = {17u, 16u}},
  .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_42 = {
  .name = "ueq-v25-42", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 2.6200f, .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .lpo = 1, .sp = FOF_SP_CONST_MIN, .spb = FOF_SPB_GOAL, .gs = 1, .der = 1, .age_depth = 1,
  .lma_explicit = 1, .fd_mode = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
  .drc = 2, .bs_off = 1, .vpp = {.ins = 10, .fde = 2}, .s2at = 6.0f, .fsr = 1,
  .sq_sine = {.on = 1, .ncut = 1, .cut = {4.0f}},
  .awr_age = 1, .awr_wt = 50, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_43 = {
  .name = "ueq-v25-43", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 165.1613f, .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .lpo = 1, .sp = FOF_SP_FREQUENCY, .der = 1, .age_depth = 1, .bd_mode = 2, .unfold_defs = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 3, .bs_off = 1,
  .fdi = 1024, .vpp = {.tgt = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 4, .goal_tier = -1,
  .sq_sine = {.on = 1, .ncut = 1, .cut = {5.0f}, .nratio = 2, .ratio = {587883u, 524288u}},
  .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_45 = {
  .name = "ueq-v25-45", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lrs_horizon = 18.0791f, .lpo = 1, .sp = FOF_SP_REVERSE_ARITY, .der = 1, .age_depth = 1, .bd_mode = 1, .fgj = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .drc = 2, .bs_off = 1, .vpp = {.updr = 1}, .fsr = 0,
  .awr_age = 1, .awr_wt = 13, .goal_tier = -1, .sine = -1, .share = 1.0};

static const FofPpCfg TPTP_UEQ_V25_07 = {
  .name = "ueq-v25-07", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1, .discount = 1,
  .sp = FOF_SP_FREQUENCY, .s2agt = 8, .der = 1, .age_depth = 1, .bd_mode = 1, .unfold_defs = 1,
  .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1, .drc = 1, .doe = 1, .bs_off = 1,
  .sims_off = 1, .vpp = {.tgt = 1, .ins = 1, .ss = 2, .sd = 20, .st = 1.0f}, .s2at = 1.5f,
  .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {13u, 1u}}, .fsr = 1,
  .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 1.0
};

static const FofPpCfg TPTP_UEQ_V25_12 = {
  .name = "ueq-v25-12", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1, .discount = 1,
  .lpo = 1, .sp = FOF_SP_ARITY, .der = 1, .age_depth = 1, .nwc100 = 120, .vorder = 1,
  .hyp_assume = 1, .drc = 1, .bs_unit = 1, .gtg = 4, .gtgl = 4,
  .vpp = {.tgt = 2, .ins = 7, .updr = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 6, .goal_tier = -1,
  .sine = -1, .share = 1.0
};

static const FofPpCfg TPTP_UEQ_V25_16 = {
  .name = "ueq-v25-16", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .sup = 1, .discount = 1,
  .sp = FOF_SP_REVERSE_FREQUENCY, .spb = FOF_SPB_GOAL, .kws = FOF_KWS_INV_PRECEDENCE, .der = 1,
  .age_depth = 1, .bd_mode = 1, .nwc100 = 300, .vorder = 1, .hyp_assume = 1, .drc = 1, .bs_off = 1,
  .vavatar = 1, .kmz = 1, .vpp = {.tgt = 1, .fde = 2}, .fsr = 1, .awr_age = 1, .awr_wt = 2,
  .goal_tier = -1, .sine = -1, .share = 1.0
};

static const FofPpCfg TPTP_UEQ_V25_24 = {
  .name = "ueq-v25-24", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lpo = 1, .sp = FOF_SP_CONST_FREQUENCY, .spb = FOF_SPB_GOAL, .der = 1, .age_depth = 1,
  .fd_mode = 1, .bd_mode = 1, .nwc100 = 100, .vorder = 1, .hyp_assume = 1, .otter_fd = 2,
  .otter_fsr = 1, .drc = 2, .bs_off = 1, .vpp = {.updr = 1}, .lrs_horizon = 13.3556f, .fsr = 1,
  .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1, .share = 1.0
};

static const FofPpCfg TPTP_UEQ_V25_30 = {
  .name = "ueq-v25-30", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .lpo = 1, .sp = FOF_SP_UNARY_FREQUENCY, .der = 1, .age_depth = 1, .bd_mode = 1,
  .nwc100 = 300, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1,
  .drc = 2, .doe = 1, .bs_off = 1, .vpp = {.tgt = 1}, .lrs_horizon = 2.695f, .fsr = 1,
  .lrs_joint = 2, .lrs_admission = 1, .lftc = 5, .lftc_explicit = 1,
  .awr_age = 1, .awr_wt = 12, .goal_tier = -1, .sine = -1, .share = 1.0
};

static const FofPpCfg TPTP_UEQ_V25_36 = {
  .name = "ueq-v25-36", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
  .lrs = 1, .sp = FOF_SP_FREQUENCY, .der = 1, .age_depth = 1, .bd_mode = 2, .unfold_defs = 1,
  .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 3, .bs_off = 1,
  .vpp = {.tgt = 2}, .lrs_horizon = 1.1541f, .fsr = 1, .awr_age = 1, .awr_wt = 28, .goal_tier = -1,
  .sine = -1, .share = 1.0
};

// Thirteen of Vampire's CASC strategies for unit equality, as
// `tools/casc/vstrat.py cfollow` decodes them, so each takes Vampire's order of
// search as well (docs/ATP/vampire_trace.md). They share TPTP_UEQ_FOLLOW_FRAC
// of the wall after the model finder's resume; the last one takes what the
// others leave.
//   dis+1002_2_to=kbo:tgt=ground:fde=unused:sp=reverse_frequency:spb=goal:nwc=3:kmz=on:kws=inv_precedence:bd=preordered
//   dis+10_1024_slsqr=13,1:to=kbo:tgt=ground:sims=off:s2agt=8:slsqc=1:slsq=on:cts=off:s2at=1.5:sd=20:doe=on:bd=preordered:ins=1:av=off:ss=included:rawr=on
//   dis+10_1024_plsq=on:drc=off:plsqr=3,10:slsq=on:fgj=on:bd=preordered:fsr=off:rawr=on
//   lrs+11_12_to=lpo:tgt=ground:drc=off:sp=unary_frequency:nwc=3:doe=on:bd=preordered
//   lrs+10_2_to=lpo:drc=off:fde=none:sp=const_frequency:spb=goal:fd=preordered:nwc=1:bd=preordered
//   lrs+10_5_tgt=ground:sp=unary_first:kmz=on:lwlo=on:lrd=on:gtgl=4:kws=precedence:bd=all:gtg=exists_all
//   lrs+10_1_to=lpo:plsq=on:drc=off:sp=const_min:bsr=unit_only:fd=preordered:slsqc=1:slsq=on:fsr=off:ss=axioms
//   lrs+10_7_to=lpo:tgt=ground:prc=on:sp=unary_frequency:s2agt=8:slsq=on:s2a=on:fgj=on:slsql=off:bd=preordered
//   dis+1011_32_anc=all:to=lpo:drc=off:sp=reverse_frequency:fs=off:fd=preordered:sac=on:avsq=on:add=on:nicw=on:bd=preordered:fsr=off
//   dis+10_4_slsqr=64,1:sp=occurrence:slsqc=1:slsq=on:st=2:s2a=on:s2at=1.2:ss=axioms
//   ott+10_20_tgt=full:drc=off:spb=intro:fd=preordered:rp=on:br=off:lftc=40:kws=inv_arity_squared:ss=axioms:sgt=80
//   ott+1666_2:3_to=lpo:drc=off:fde=unused:sp=reverse_frequency:bce=on:flr=on:slsq=on:avsqc=1:s2pl=on:avsq=on:avsqr=1,16:bs=on:bd=all:nm=70:ins=25
//   lrs+10_1:5_sil=64000:tgt=ground:sp=unary_first:kmz=on:i=32929:gtgl=4:kws=precedence:bd=all:gtg=exists_all:lwlo=on:lrd=on
//     (entry 39 of the 2025 schedule, CASC/Schedules.cpp:5267)
// Shares are relative weights in the time left for this list. The original
// fit used tools/casc/fit_inproc_ueq_slots.py at a 15 s wall. Both
// entry 39's share and TPTP_UEQ_FOLLOW_FRAC were measured on all 1,180 unit
// equality problems of TPTP v10.0.0 (docs/ATP/README.md).
#define TPTP_UEQ_FOLLOW_FRAC 0.42
enum { UEQ_PLSQ = 2, UEQ_CMIN = 6, UEQ_SLSQ = 9, UEQ_39 = 12 };
static const FofPpCfg TPTP_UEQ_FOLLOW[] = {
  {.name = "ueq-vamp-ikws", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .vavatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .spb = FOF_SPB_GOAL, .kws = FOF_KWS_INV_PRECEDENCE, .der = 1,
   .age_depth = 1, .bd_mode = 1, .nwc100 = 300, .vorder = 1, .hyp_assume = 1, .drc = 1, .bs_off = 1,
   .kmz = 1, .vpp = {.tgt = 1, .fde = 2}, .fsr = 1, .awr_age = 1, .awr_wt = 2, .goal_tier = -1,
   .sine = -1, .share = 0.38},
  {.name = "ueq-vamp-slsq", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1, .discount = 1,
   .sp = FOF_SP_FREQUENCY, .s2agt = 8, .der = 1, .age_depth = 1, .bd_mode = 1, .unfold_defs = 1,
   .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1, .drc = 1, .doe = 1, .bs_off = 1,
   .sims_off = 1, .vpp = {.tgt = 1, .ins = 1, .ss = 2, .sd = 20, .st = 1.0f}, .s2at = 1.5f,
   .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {13u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 0.37},
  [UEQ_PLSQ] = {.name = "ueq-vamp-plsq", .select = CNF_SELECT_VAMP_10, .avatar = 1, .vavatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .der = 1, .age_depth = 1, .bd_mode = 1, .fgj = 1, .unfold_defs = 1,
   .vorder = 1, .hyp_assume = 1, .drc = 2, .bs_off = 1,
   .sq_pos = {.on = 1, .nratio = 2, .ratio = {3u, 10u}}, .sq_sine = {.on = 1}, .fsr = 0,
   .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 0.31},
  {.name = "ueq-vamp-ufreq", .select = CNF_SELECT_LOOKAHEAD_11, .avatar = 1, .sup = 1,
   .discount = 0, .lrs = 1, .lpo = 1, .sp = FOF_SP_UNARY_FREQUENCY, .der = 1, .age_depth = 1,
   .bd_mode = 1, .nwc100 = 300, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2,
   .otter_fsr = 1, .drc = 2, .doe = 1, .bs_off = 1, .vpp = {.tgt = 1}, .fsr = 1, .awr_age = 1,
   .awr_wt = 12, .goal_tier = -1, .sine = -1, .share = 0.42},
  {.name = "ueq-vamp-cfreq", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_CONST_FREQUENCY, .spb = FOF_SPB_GOAL, .der = 1,
   .age_depth = 1, .fd_mode = 1, .bd_mode = 1, .nwc100 = 100, .vorder = 1, .hyp_assume = 1,
   .otter_fd = 2, .otter_fsr = 1, .drc = 2, .bs_off = 1, .vpp = {.updr = 1}, .fsr = 1,
   .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1, .share = 0.23},
  {.name = "ueq-vamp-ufirst", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lrs_joint = 2, .lrs_weight_only = 1, .lrs_admission = 1, .lrs_retroactive = 1,
   .sp = FOF_SP_UNARY_FIRST, .kws = FOF_KWS_PRECEDENCE, .der = 1, .age_depth = 1,
   .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1,
   .bs_off = 1, .kmz = 1, .gtg = 3, .gtgl = 4, .vpp = {.tgt = 1}, .fsr = 1, .awr_age = 1,
   .awr_wt = 5, .goal_tier = -1, .sine = -1, .share = 0.23},
  [UEQ_CMIN] = {.name = "ueq-vamp-cmin", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_CONST_MIN, .bsr = 2, .der = 1, .age_depth = 1, .fd_mode = 1,
   .bd_mode = 2, .unfold_defs = 1, .input_eq_resolution = 1, .vorder = 1, .hyp_assume = 1,
   .otter_fd = 2, .drc = 2, .bs_off = 1, .vpp = {.ss = 1, .st = 1.0f}, .sq_pos = {.on = 1},
   .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}}, .fsr = 0, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.21},
  {.name = "ueq-vamp-s2a", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_UNARY_FREQUENCY, .s2a_formula = 1, .s2agt = 8, .der = 1,
   .age_depth = 1, .bd_mode = 1, .fgj = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1,
   .prc = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1, .vpp = {.tgt = 1},
   .sq_sine = {.on = 1, .layered = 2}, .fsr = 1, .awr_age = 1, .awr_wt = 7, .goal_tier = -1,
   .sine = -1, .share = 0.24},
  {.name = "ueq-vamp-anc", .select = CNF_SELECT_LOOKAHEAD_1011, .avatar = 1, .sup = 1,
   .discount = 1, .sac = 1, .lpo = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .der = 1, .age_depth = 1,
   .fd_mode = 1, .bd_mode = 1, .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .drc = 2,
   .bs_off = 1, .fs_off = 1, .vavatar = 1, .anc = 3, .add = 1, .nicw = 1, .sq_avatar = {.on = 1},
   .fsr = 0, .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1, .share = 0.29},
  [UEQ_SLSQ] = {.name = "ueq-vamp-slsq64", .select = CNF_SELECT_VAMP_10, .avatar = 1, .vavatar = 1, .sup = 1,
   .discount = 1, .sp = FOF_SP_OCCURRENCE, .s2a_formula = 1, .s2at = 1.2f, .der = 1,
   .age_depth = 1, .bd_mode = 2, .input_eq_resolution = 1, .unfold_defs = 1, .vorder = 1,
   .hyp_assume = 1, .drc = 1, .bs_off = 1, .vpp = {.ss = 1, .st = 2.0f},
   .sq_sine = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {64u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .share = 0.28},
  {.name = "ueq-vamp-ott-arity", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_INTRO, .kws = FOF_KWS_INV_ARITY_SQUARED, .der = 1,
   .no_br = 1, .age_depth = 1, .fd_mode = 1, .bd_mode = 2, .input_eq_resolution = 1,
   .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2,
   .bs_off = 1, .vpp = {.tgt = 2, .ss = 1, .sgt = 80, .st = 1.0f}, .fsr = 1, .awr_age = 1,
   .awr_wt = 20, .goal_tier = -1, .sine = -1, .share = 0.12},
  {.name = "ueq-vamp-ott-avsq", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .lpo = 1,
   .sp = FOF_SP_REVERSE_FREQUENCY, .s2pl = 1, .der = 1, .bce = 1,
   .age_depth = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2,
   .flr = 1, .vpp = {.ins = 25, .fde = 2}, .sq_sine = {.on = 1},
   .sq_avatar = {.on = 1, .ncut = 1, .cut = {1.0f}, .nratio = 2, .ratio = {1u, 16u}}, .fsr = 1,
   .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = -1, .share = 0.09},
  [UEQ_39] = {.name = "ueq-v25-39", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lrs_horizon = 1.9436f, .lrs_joint = 2, .lrs_weight_only = 1, .lrs_admission = 1, .lrs_retroactive = 1,
   .lftc = 5, .lftc_explicit = 1,
   .sp = FOF_SP_UNARY_FIRST, .kws = FOF_KWS_PRECEDENCE, .der = 1, .age_depth = 1, .unfold_defs = 1,
   .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1, .bs_off = 1, .kmz = 1,
   .gtg = 3, .gtgl = 4, .vpp = {.tgt = 1}, .fsr = 1, .awr_age = 1, .awr_wt = 5, .goal_tier = -1,
   .sine = -1, .share = 4.0},
};

#include "unit_definition.c"
#include "lattice_order.c"
#include "unit_proof.c"
#include "detachment.c"
#include "constructor_search.c"
#include "ground_join.c"
#include "isolated.c"
#include "fixed_point.c"
#include "equation_diagram.c"
#include "relation_order.c"
#include "hol_lane.c"

typedef enum { UEQ_GUESS_NONE, UEQ_GUESS_LPO, UEQ_GUESS_BEFORE, UEQ_GUESS_AFTER } UeqGuess;

// Entry 39 uses unary-first precedence and estimates goals from rare
// symbols. At or below the frequency limit every symbol is rare.
static UeqGuess tptp_ueq_guess(FolClause **clauses, const u8 *goals, int count) {
  const FofPpCfg *cfg = &TPTP_UEQ_FOLLOW[UEQ_39];
  u8 limit = fof_gtg_limit(cfg);
  if (!g_tptp_load.unit_input || count <= limit || count > 600 || goals == NULL ||
      g_oe_form[count - 1].clause_end != count || !fof_gtg_prepare(goals, count, cfg->gtg, limit) ||
      !g_fof_gtg_cache.unary) {
    return UEQ_GUESS_NONE;
  }
  int positive = 0, marked = 0, ground = 0, branching = 0;
  for (int i = 0; i < count; i++) {
    const FolLit *lit = &clauses[i]->lits[0];
    if (lit->sign) {
      continue;
    }
    positive++;
    int fact = fof_term_is_ground(lit->atom);
    ground += fact;
    if (g_fof_gtg_cache.formulas[i]) {
      marked++;
      if (fact) {
        Term a = term_ctr_at(lit->atom, 0u);
        Term b = term_ctr_at(lit->atom, 1u);
        branching += (term_tag(a) == TAG_CTR && term_ctr_n(a) > 1u) ||
                     (term_tag(b) == TAG_CTR && term_ctr_n(b) > 1u);
      }
    }
  }
  if (marked * 2 <= positive) {
    return UEQ_GUESS_NONE;
  }
  if (branching >= 2) {
    return UEQ_GUESS_BEFORE;
  }
  return ground == 0 ? UEQ_GUESS_AFTER : UEQ_GUESS_LPO;
}

// Vampire's champions for unit equality (CASC/Schedules.cpp:5223-5225, getCasc2025Schedule):
// with several workers, half of them run these first with no limit (PortfolioMode.cpp:256).
//   lrs+10_1:1_tgt=full:lwlo=on:lrd=on:fgj=on:ins=10:urr=on_0
//   dis+10_1:10_tgt=ground:drc=off:spb=goal:i=245130:fgj=on:rawr=on:fsr=off_0
//   ott+10_1:14_tgt=full:drc=off:fde=unused:spb=goal:nwc=2.0:i=275269:gtg=all:bd=preordered:
//     gtgl=5:slsq=on:slsqc=2:slsqr=4,1:s2at=10.0_0
static const FofPpCfg TPTP_UEQ_CHAMPIONS[] = {
  {.name = "ueq-champ-lrs", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lrs_joint = 2, .lrs_weight_only = 1, .lrs_admission = 1, .lrs_retroactive = 1,
   .sp = FOF_SP_FREQUENCY, .urr = 3, .der = 1, .age_depth = 1, .bd_mode = 2, .fgj = 1,
   .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 1,
   .bs_off = 1, .vpp = {.tgt = 2, .ins = 10}, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 1.0},
  {.name = "ueq-champ-dis", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 1,
   .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL, .der = 1, .age_depth = 1, .bd_mode = 2, .fgj = 1,
   .unfold_defs = 1, .vorder = 1, .hyp_assume = 1, .drc = 2, .bs_off = 1, .vavatar = 1,
   .vpp = {.tgt = 1}, .fsr = 0, .awr_age = 1, .awr_wt = 10, .goal_tier = -1, .sine = -1,
   .share = 1.0},
  {.name = "ueq-champ-ott", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1, .discount = 0,
   .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL, .der = 1, .age_depth = 1, .bd_mode = 1,
   .nwc100 = 200, .vorder = 1, .hyp_assume = 1, .otter_fd = 2, .otter_fsr = 1, .drc = 2,
   .bs_off = 1, .gtg = 1, .gtgl = 5, .vpp = {.tgt = 2, .fde = 2}, .s2at = 10.0f,
   .sq_sine = {.on = 1, .ncut = 1, .cut = {2.0f}, .nratio = 2, .ratio = {4u, 1u}}, .fsr = 1,
   .awr_age = 1, .awr_wt = 14, .goal_tier = -1, .sine = -1, .share = 1.0},
};

// LAT391-1's Vampire dis+1011_32 strategy: LPO, reverse-frequency
// precedence, preordered demodulation, and anc=all with split at activation.
static const FofPpCfg TPTP_UEQ_AVATAR = {
  .name = "ueq-lpo-avatar", .select = CNF_SELECT_LOOKAHEAD_1011, .sup = 1,
  .avatar = 1, .sac = 1, .vavatar = 1, .anc = 3, .vorder = 1,
  .discount = 1, .lpo = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
  .fd_mode = 1, .bd_mode = 1, .drc = 2, .bs_off = 1, .fs_off = 1,
  .der = 1, .unfold_defs = 1, .age_depth = 1,
  .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1,
};

// Standalone TFA replay of Vampire's lrs+1002_1. AVATAR checks ground arithmetic
// components and the lane loads no theory axioms.
static const FofPpCfg TPTP_TFA_VCASC_LRS = {
  .name = "vc-tfa-lrs+1002_1", .select = CNF_SELECT_VAMP_1002, .avatar = 1, .lrs = 1,
  .sp = FOF_SP_FREQUENCY, .sup = 1, .lpo = 1, .fsr = 1, .urr = 2, .der = 1, .age_depth = 1,
  .bd_mode = 2, .input_eq_resolution = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .unfold_defs = 1,
  .drc = 1, .bs_off = 1, .tha = 1, .smt = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1,
  .sine = -1, .formula_sine = &TPTP_SINE_VC4, .share = 1.0,
};

static const TptpUeqLane TPTP_UEQ_TWEE_RAW = {
  .name = "twee-raw", .steps = 500000u, .cp_weight_mode = 8u, .cp_set_ir_budget = 5u,
  .preset_wm = 1u, .canon = 0u, .flatten_goal = 1u, .simpler_join = 1u, .lazy_ground_join = 1u,
  .backward_subsume = 1u, .backward_demod = 1u, .cp_set_interreduce = 1u,
  .orphan_murder = 1u, .use_w2_off = 1u,
};
static const TptpUeqLane TPTP_UEQ_EQUALS = {
  .name = "equals", .steps = 500000u, .cp_weight_mode = 0xffu,
  .canon = 1u, .equals_goal = 2u, .preset_wm = 1u,
};
static const TptpUeqLane TPTP_UEQ_UNFOLD_TGT_BD = {
  .name = "unfold-tgt-bd", .steps = 500000u, .cp_weight_mode = 0u,
  .awr_age = 1u, .awr_wt = 4u, .canon = 1u, .def_unfold = 2u,
  .tgt_mode = 1u, .tgt_fold = 1u, .backward_demod = 1u, .forward_subsume = 1u, .lrs = 1u,
};
static const TptpUeqLane TPTP_UEQ_ENCOMPASS = {
  .name = "encompass", .steps = 5000000u, .cp_weight_mode = 0xffu,
  .canon = 1u, .preset_wm = 1u, .encompass_demod = 1u,
};
static const TptpUeqLane TPTP_UEQ_WM = {
  .name = "wm", .steps = 500000u, .cp_weight_mode = 0xffu,
  .canon = 1u, .preset_wm = 1u,
};
static const TptpUeqLane TPTP_UEQ_NARROWQ = {
  .name = "narrowq", .steps = 500000u, .cp_weight_mode = 0xffu,
  .canon = 1u, .preset_wm = 1u, .narrow_queue = 1u,
};
static const TptpUeqLane TPTP_UEQ_OTTER_LPO = {
  .name = "otter-lpo", .sym_prec = "const-frequency", .steps = 500000u,
  .cp_weight_mode = 0u, .awr_age = 1u, .awr_wt = 2u,
  .canon = 1u, .use_lpo = 1u, .spb_goal = 1u, .use_otter = 1u, .otter_raw = 1u,
  .ir_run_order = 1u, .otter_exit = 1u, .pop_rules_only = 1u, .mixmost_nf = 1u,
  .no_eager_sweep = 1u, .forward_subsume = 1u, .orphan_murder = 1u, .lrs = 1u,
};
static const TptpUeqLane TPTP_UEQ_LPO_CAP = {
  .name = "lpo-cap", .sym_prec = "reverse-frequency", .steps = 500000u,
  .cp_weight_mode = 0u, .awr_age = 1u, .awr_wt = 32u, .max_cp_side = 150u,
  .canon = 1u, .use_lpo = 1u, .backward_demod = 1u, .forward_subsume = 1u,
};
static const TptpUeqLane TPTP_UEQ_KWS_PREC = {
  .name = "kws-prec", .steps = 500000u, .def_unfold = 1u, .sym_prec = "unary-frequency",
  .kws = "precedence", .kmz = 1u, .cp_weight_mode = 0u, .awr_age = 1u, .awr_wt = 4u,
  .canon = 1u, .tgt_mode = 1u, .tgt_fold = 1u, .backward_demod = 1u, .forward_subsume = 1u,
  .lrs = 1u,
};
static const TptpUeqLane TPTP_UEQ_LPO_GROUND = {
  .name = "lpo-ground", .steps = 500000u, .def_unfold = 1u, .sym_prec = "unary-frequency",
  .cp_weight_mode = 0u, .awr_age = 1u, .awr_wt = 12u, .canon = 1u, .use_lpo = 1u,
  .tgt_mode = 2u, .tgt_fold = 1u, .backward_demod = 1u, .bd_preordered = 1u,
  .forward_subsume = 1u, .lrs = 1u,
};
static const TptpUeqLane TPTP_UEQ_LPO_GOAL = {
  .name = "lpo-goal", .steps = 500000u, .def_unfold = 1u, .sym_prec = "arity", .spb_goal = 1u,
  .cp_weight_mode = 0u, .awr_age = 1u, .awr_wt = 32u, .canon = 1u, .use_lpo = 1u,
  .backward_demod = 1u, .forward_subsume = 1u, .lrs = 1u,
};
static const TptpUeqLane TPTP_UEQ_TGT_FOLD = {
  .name = "tgt-fold", .steps = 500000u, .cp_weight_mode = 0xffu,
  .canon = 1u, .tgt_mode = 1u, .tgt_fold = 1u, .sine = 1u,
};

static int tptp_term_has_var(Term t, u32 depth) {
  if (depth >= 128u) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    return 1;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (tptp_term_has_var(term_ctr_at(t, i), depth + 1u)) {
      return 1;
    }
  }
  return 0;
}

static int tptp_term_has_fun(Term t, u32 depth) {
  if (depth >= 128u || term_tag(t) != TAG_CTR) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  if (n > 0u) {
    return 1;
  }
  return 0;
}

// Effectively propositional (Bernays-Schoenfinkel) or ground: either no
// non-constant function symbol occurs inside any atom, or no variable occurs
// anywhere (finite Herbrand universe, e.g. ALG015+1).
static int tptp_is_epr(FolClause **clauses, int count) {
  if (count <= 0) {
    return 0;
  }
  int has_var = 0;
  int has_fun = 0;
  for (int i = 0; i < count; i++) {
    const FolClause *c = clauses[i];
    if (c == NULL) {
      continue;
    }
    for (u32 j = 0u; j < c->n_lits; j++) {
      Term a = c->lits[j].atom;
      if (term_tag(a) != TAG_CTR) {
        continue;
      }
      u32 ar = term_ctr_n(a);
      for (u32 k = 0u; k < ar; k++) {
        Term arg = term_ctr_at(a, k);
        if (!has_var && tptp_term_has_var(arg, 0u)) {
          has_var = 1;
        }
        if (!has_fun && tptp_term_has_fun(arg, 0u)) {
          has_fun = 1;
        }
        if (has_var && has_fun) {
          return 0;
        }
      }
    }
  }
  return (!has_var || !has_fun) ? 1 : 0;
}

// Function-free but for the sort tags of a typed input: bounded model
// checking problems (HWV03x_7 to HWV05x_7) are.
static int tptp_typed_is_epr(FolClause **clauses, int count) {
  int has_var = 0;
  for (int i = 0; i < count; i++) {
    const FolClause *c = clauses[i];
    for (u32 j = 0u; c != NULL && j < c->n_lits; j++) {
      Term a = c->lits[j].atom;
      for (u32 k = 0u; term_tag(a) == TAG_CTR && k < term_ctr_n(a); k++) {
        Term t = term_ctr_at(a, k);
        if (term_tag(t) == TAG_CTR && term_ctr_n(t) == 1u && te_tag_label(term_ext(t))) {
          t = term_ctr_at(t, 0u);
        }
        if (tptp_term_has_fun(t, 0u)) {
          return 0;
        }
        has_var |= term_tag(t) == TAG_FVR;
      }
    }
  }
  return has_var;
}

static int tptp_is_horn(FolClause **clauses, int count) {
  for (int i = 0; i < count; i++) {
    const FolClause *c = clauses[i];
    if (c == NULL) {
      continue;
    }
    u32 pos = 0u;
    for (u32 j = 0u; j < c->n_lits; j++) {
      if (c->lits[j].sign == 0u) {
        if (++pos > 1u) {
          return 0;
        }
      }
    }
  }
  return 1;
}

static int tptp_status_decided(const char *st) {
  return st != NULL && (strcmp(st, "Theorem") == 0 || strcmp(st, "Unsatisfiable") == 0 ||
                        strcmp(st, "Satisfiable") == 0 || strcmp(st, "CounterSatisfiable") == 0);
}

// A completion lane on the clausal input after the clausal phases, traced
// (THVM_TPTP_TRACE) as ueq-<name> like the clausal lanes: r=1 a proof, 2 a model.
static const char *tptp_ueq_tail_lane(FolClause **clauses, const u8 *goals, int count,
                                      double end, const TptpUeqLane *lane) {
  double now = cli_wall_now();
  const char *st = tptp_ueq_run_lane(0, clauses, goals, count, end, lane);
  if (g_tptp_trace) {
    int r = !tptp_status_decided(st)                                                  ? 0
            : strcmp(st, "Satisfiable") == 0 || strcmp(st, "CounterSatisfiable") == 0 ? 2
                                                                                       : 1;
    fprintf(stderr, "tptp lane ueq-%-16s %7.3f..%7.3f r=%d\n", lane->name, now - g_tptp_t0,
            cli_wall_now() - g_tptp_t0, r);
  }
  return st;
}

// THVM_TPTP_LANE=cfg:KEY=VALUE,...: a clausal lane spelled out by its FofPpCfg fields, so a
// configuration runs in process without a build (tools/casc/vstrat.py spec writes one from a
// Vampire strategy string).  awr=A:W, fsine=TOLERANCE/DEPTH/GENERALITY/INCLUDED (formula SInE),
// tfa_fsine=TOLERANCE/DEPTH/GENERALITY/0 before erasure, vpp.st a float.
// Other keys are integer fields. Unnamed fields are zero, apart from
// sup=1, goal_tier=-1 and sine=-1.  cnf=1|2|3 loads the problem with the definitional CNF,
// Vampire's naming or Vampire's NewCNF at naming threshold nm (tptp_lane_load).
typedef struct {
  const char *key;
  size_t      off;
  size_t      size;
} TptpCfgField;

#define TPTP_CFG_FIELD(f) {#f, offsetof(FofPpCfg, f), sizeof(((FofPpCfg *)0)->f)}
static const TptpCfgField TPTP_CFG_FIELDS[] = {
  TPTP_CFG_FIELD(select),   TPTP_CFG_FIELD(avatar),      TPTP_CFG_FIELD(sac),
  TPTP_CFG_FIELD(cdcl_chrono), TPTP_CFG_FIELD(lsd),
  TPTP_CFG_FIELD(lrs),      TPTP_CFG_FIELD(lrs_retroactive), TPTP_CFG_FIELD(lrs_joint),
  TPTP_CFG_FIELD(lrs_admission), TPTP_CFG_FIELD(lrs_weight_only),
  TPTP_CFG_FIELD(sp),       TPTP_CFG_FIELD(spb),
  TPTP_CFG_FIELD(s2a),      TPTP_CFG_FIELD(s2a_formula), TPTP_CFG_FIELD(s2agt),
  TPTP_CFG_FIELD(s2a_naming), TPTP_CFG_FIELD(s2a_source), TPTP_CFG_FIELD(s2pl),
  TPTP_CFG_FIELD(max_lits), TPTP_CFG_FIELD(max_vars),
  TPTP_CFG_FIELD(slsq),     TPTP_CFG_FIELD(sup),
  TPTP_CFG_FIELD(discount), TPTP_CFG_FIELD(goal_tier),   TPTP_CFG_FIELD(sine),
  TPTP_CFG_FIELD(lpo),      TPTP_CFG_FIELD(fsr),         TPTP_CFG_FIELD(bsr),
  TPTP_CFG_FIELD(urr_sym),
  TPTP_CFG_FIELD(urr),      TPTP_CFG_FIELD(der),         TPTP_CFG_FIELD(cond),
  TPTP_CFG_FIELD(ep),
  TPTP_CFG_FIELD(etr),
  TPTP_CFG_FIELD(erd_off),
  TPTP_CFG_FIELD(updr_off),
  TPTP_CFG_FIELD(bce),      TPTP_CFG_FIELD(no_br),       TPTP_CFG_FIELD(rev_pol),
  TPTP_CFG_FIELD(kws),      TPTP_CFG_FIELD(kmz),         TPTP_CFG_FIELD(age_depth),
  TPTP_CFG_FIELD(vav_fsr),  TPTP_CFG_FIELD(vav_thaw_fs),
  TPTP_CFG_FIELD(vav_pick_fs), TPTP_CFG_FIELD(vav_queue),
  TPTP_CFG_FIELD(otter_fsr), TPTP_CFG_FIELD(otter_fd),   TPTP_CFG_FIELD(split_entry),
  TPTP_CFG_FIELD(fd_mode),
  TPTP_CFG_FIELD(bd_mode),  TPTP_CFG_FIELD(fgj),
  TPTP_CFG_FIELD(fdi),
  TPTP_CFG_FIELD(input_eq_resolution),                   TPTP_CFG_FIELD(sos),
  TPTP_CFG_FIELD(sos_units),
  TPTP_CFG_FIELD(unfold_defs),                           TPTP_CFG_FIELD(tgt),
  TPTP_CFG_FIELD(vq),       TPTP_CFG_FIELD(vorder),      TPTP_CFG_FIELD(lcm),
  TPTP_CFG_FIELD(hyp_assume), TPTP_CFG_FIELD(prc),       TPTP_CFG_FIELD(er),
  TPTP_CFG_FIELD(drc),
  TPTP_CFG_FIELD(doe),      TPTP_CFG_FIELD(bs_off),      TPTP_CFG_FIELD(fs_off),
  TPTP_CFG_FIELD(sims_off), TPTP_CFG_FIELD(vavatar),     TPTP_CFG_FIELD(aac_none),
  TPTP_CFG_FIELD(amm_off),  TPTP_CFG_FIELD(anc),         TPTP_CFG_FIELD(acc),
  TPTP_CFG_FIELD(flr),      TPTP_CFG_FIELD(cnf),         TPTP_CFG_FIELD(nm),
  TPTP_CFG_FIELD(fsd),
  TPTP_CFG_FIELD(bsd),
  TPTP_CFG_FIELD(gs),
  TPTP_CFG_FIELD(irw),
  TPTP_CFG_FIELD(sfv_off),
  TPTP_CFG_FIELD(bs_unit),  TPTP_CFG_FIELD(cts_off), TPTP_CFG_FIELD(cn),
  TPTP_CFG_FIELD(alpa),     TPTP_CFG_FIELD(add),
  TPTP_CFG_FIELD(vpp.ss),   TPTP_CFG_FIELD(vpp.sd),
  TPTP_CFG_FIELD(vpp.sgt),  TPTP_CFG_FIELD(vpp.updr),    TPTP_CFG_FIELD(vpp.fde),
  TPTP_CFG_FIELD(vpp.ins),  TPTP_CFG_FIELD(vpp.erd),     TPTP_CFG_FIELD(vpp.gsp),
  TPTP_CFG_FIELD(vpp.tgt),
  TPTP_CFG_FIELD(gtg),
  TPTP_CFG_FIELD(thi),
  TPTP_CFG_FIELD(smt),
  TPTP_CFG_FIELD(smt_pred),
  TPTP_CFG_FIELD(smt_fun),
  TPTP_CFG_FIELD(smt_fixed), TPTP_CFG_FIELD(smt_product),
  TPTP_CFG_FIELD(bound_res),
  TPTP_CFG_FIELD(ac_cancel),
  TPTP_CFG_FIELD(tha),
  TPTP_CFG_FIELD(ev),
  TPTP_CFG_FIELD(canc),
  TPTP_CFG_FIELD(gve),
  TPTP_CFG_FIELD(int_bijection),
  TPTP_CFG_FIELD(sel_untag), TPTP_CFG_FIELD(urr_tags),
  TPTP_CFG_FIELD(tfa_iff),
  TPTP_CFG_FIELD(tfa_simple),
  TPTP_CFG_FIELD(tfa_descent),
  TPTP_CFG_FIELD(tf0_projection),
  TPTP_CFG_FIELD(sorts),
  TPTP_CFG_FIELD(net),
  TPTP_CFG_FIELD(theory_flattening),
  TPTP_CFG_FIELD(ev_offset),
  TPTP_CFG_FIELD(norm_ineq),
  TPTP_CFG_FIELD(ev_keep),
  TPTP_CFG_FIELD(uwa_unit),
  TPTP_CFG_FIELD(uwa_sup),
};
#undef TPTP_CFG_FIELD

static int tptp_cfg_tfa_fsine(AtpSineOptions *out, const char *val) {
  if (strcmp(val, "0") == 0) {
    *out = (AtpSineOptions){0};
    return 1;
  }
  char *end;
  double tolerance = strtod(val, &end);
  if (end == val || *end != '/' || !fof_sine_tolerance_ok(tolerance)) {
    return 0;
  }
  u32 fields[2];
  for (int i = 0; i < 2; i++) {
    const char *start = end + 1;
    if (*start < '0' || *start > '9') {
      return 0;
    }
    unsigned long long parsed = strtoull(start, &end, 10);
    if (*end != '/' || parsed > UINT32_MAX) {
      return 0;
    }
    fields[i] = (u32)parsed;
  }
  // The typed reader receives flattened text without include provenance.
  if (strcmp(end + 1, "0") != 0) {
    return 0;
  }
  *out = (AtpSineOptions){.tolerance = (float)tolerance, .depth = fields[0], .generality = fields[1]};
  return 1;
}

static int tptp_cfg_set(FofPpCfg *c, AtpSineOptions *sine, const char *key, const char *val) {
  if ((strcmp(key, "slsq") != 0 || val[0] < '0' || val[0] > '9') &&
      fof_sq_set(c, key, val)) {
    return 1;
  }
  if (strcmp(key, "nwc") == 0) {
    c->nwc100 = cnf_parse_nwc(val);
    return c->nwc100 != 0u;
  }
  if (strcmp(key, "awr") == 0) {
    return sscanf(val, "%u:%u", &c->awr_age, &c->awr_wt) == 2;
  }
  if (strcmp(key, "tfa_fsine") == 0) {
    return tptp_cfg_tfa_fsine(&c->tfa_fsine, val);
  }
  if (strcmp(key, "fsine") == 0) {
    unsigned depth = 0u, gen = 0u, incl = 0u;
    if (sscanf(val, "%f/%u/%u/%u", &sine->tolerance, &depth, &gen, &incl) != 4) {
      return 0;
    }
    sine->depth = depth;
    sine->generality = gen;
    sine->included_only = (u8)(incl != 0u);
    c->formula_sine = sine;
    return 1;
  }
  if (strcmp(key, "s2at") == 0) {
    char *end;
    float tolerance = strtof(val, &end);
    if (end == val || *end != '\0' ||
        !(tolerance == -1.0f || (tolerance >= 0.0f && isfinite(tolerance)))) {
      return 0;
    }
    c->s2at = tolerance;
    return 1;
  }
  if (strcmp(key, "vpp.st") == 0) {
    c->vpp.st = (float)atof(val);
    return 1;
  }
  if (strcmp(key, "lrs_horizon") == 0) {
    char *end;
    float horizon = strtof(val, &end);
    if (end == val || *end != '\0' || !(horizon > 0.0f && isfinite(horizon))) {
      return 0;
    }
    c->lrs_horizon = horizon;
    return 1;
  }
  char *end;
  long v = strtol(val, &end, 10);
  if (end == val || *end != '\0') {
    return 0;
  }
  if (strcmp(key, "rnwc") == 0) {
    if (v < 0 || v > 1) {
      return 0;
    }
    c->rnwc = (u8)v;
    return 1;
  }
  if (strcmp(key, "nwc10") == 0) {
    if (v < 0 || v > UINT32_MAX / 10u) {
      return 0;
    }
    c->nwc100 = (u32)v * 10u;
    return 1;
  }
  if (strcmp(key, "vgen") == 0) {
    if (v < 0 || v > 1) {
      return 0;
    }
    c->vgen = (u8)v;
    c->vgen_explicit = 1u;
    return 1;
  }
  if ((strcmp(key, "vorder") == 0 && (v < 0 || v > FOF_VORDER_INPUT)) ||
      (strcmp(key, "cnf") == 0 && (v < 0 || v > 1 + FOF_CNF_VAMPIRE_NEW)) ||
      (strcmp(key, "nm") == 0 && (v < -1 || v > INT_MAX)) ||
      (strcmp(key, "lsd") == 0 && (v < 0 || v > INT_MAX)) ||
      (strcmp(key, "fdi") == 0 && (v < 0 || v > INT_MAX)) ||
      (strcmp(key, "spb") == 0 && (v < 0 || v > FOF_SPB_INTRO)) ||
      (strcmp(key, "s2a_source") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "s2a_naming") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "s2pl") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "sos_units") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "ep") == 0 && (v < 0 || v > 4)) ||
      (strcmp(key, "fsd") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "bsd") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "gs") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "irw") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "sfv_off") == 0 && (v < 0 || v > 1)) ||
      ((strcmp(key, "cts_off") == 0 || strcmp(key, "cn") == 0) && (v < 0 || v > 1)) ||
      (strcmp(key, "alpa") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "vav_pick_fs") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "add") == 0 && (v < 0 || v > 2)) ||
      ((strcmp(key, "vav_queue") == 0 || strcmp(key, "vav_fsr") == 0 ||
        strcmp(key, "vav_thaw_fs") == 0) && (v < 0 || v > 1)) ||
      ((strcmp(key, "bs_unit") == 0 || strcmp(key, "bs_off") == 0) && (v < 0 || v > 1)) ||
      (strcmp(key, "etr") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "erd_off") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "vpp.erd") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "updr_off") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "vpp.updr") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "vpp.fde") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "otter_fd") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "otter_fsr") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "split_entry") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "hyp_assume") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "er") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "prc") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "cdcl_chrono") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "lrs_retroactive") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "lrs_joint") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "lrs_weight_only") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "lrs_admission") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "thi") == 0 && (v < 0 || v > 4)) ||
      (strcmp(key, "smt") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "smt_pred") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "smt_fun") == 0 && (v < 0 || v > 8)) ||
      (strcmp(key, "smt_fixed") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "smt_product") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "bound_res") == 0 && (v < 0 || v > 3)) ||
      (strcmp(key, "ac_cancel") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "tha") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "ev") == 0 && (v < 0 || v > (int)FOL_EV_OFF)) ||
      (strcmp(key, "int_bijection") == 0 && (v < 0 || v > 3)) ||
      (strcmp(key, "sel_untag") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "urr_sym") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "urr_tags") == 0 && (v < 0 || v > 3)) ||
      (strcmp(key, "tfa_iff") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "sorts") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "net") == 0 && (v < 0 || v > 1)) ||
      ((!strcmp(key, "tfa_descent") || !strcmp(key, "tf0_projection")) && (v < 0 || v > 1)) ||
      (strcmp(key, "tfa_simple") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "theory_flattening") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "canc") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "gve") == 0 && (v < 0 || v > 3)) ||
      (strcmp(key, "ev_offset") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "norm_ineq") == 0 && (v < 0 || v > 2)) ||
      (strcmp(key, "ev_keep") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "uwa_unit") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "uwa_sup") == 0 && (v < 0 || v > 1)) ||
      (strcmp(key, "max_lits") == 0 && v != 0 && (v < FOL_WIDE_LITS || v > FOL_MAX_LITS)) ||
      (strcmp(key, "max_vars") == 0 && (v < 0 || v > FOL_RENAME_OFFSET)) ||
      (strcmp(key, "gtg") == 0 && (v < FOF_GTG_OFF || v > FOF_GTG_POSITION))) {
    return 0;
  }
  if (strcmp(key, "lma") == 0) {
    if (v < 0 || v > 1) {
      return 0;
    }
    c->lma = (u8)v;
    c->lma_explicit = 1u;
    return 1;
  }
  if (strcmp(key, "lftc") == 0) {
    if (v < 0 || v > 100) {
      return 0;
    }
    c->lftc = (u8)v;
    c->lftc_explicit = 1u;
    return 1;
  }
  if (strcmp(key, "gtgl") == 0) {
    if (v < 0 || v > UINT8_MAX) {
      return 0;
    }
    c->gtgl = (u8)v;
    c->gtgl_explicit = 1u;
    return 1;
  }
  for (size_t i = 0; i < sizeof TPTP_CFG_FIELDS / sizeof TPTP_CFG_FIELDS[0]; i++) {
    const TptpCfgField *f = &TPTP_CFG_FIELDS[i];
    if (strcmp(f->key, key) != 0) {
      continue;
    }
    char *at = (char *)c + f->off;
    switch (f->size) {
      case 1: {
        u8 x = (u8)v;
        memcpy(at, &x, 1);
        return 1;
      }
      case 4: {
        int32_t x = (int32_t)v;
        memcpy(at, &x, 4);
        return 1;
      }
      case 8: {
        int64_t x = (int64_t)v;
        memcpy(at, &x, 8);
        return 1;
      }
      default:
        return 0;
    }
  }
  return 0;
}

static int tptp_cfg_edit(const char *spec, FofPpCfg *c, AtpSineOptions *sine) {
  const char *p = spec;
  while (*p != '\0') {
    char   item[96];
    size_t n = strcspn(p, ",");
    if (n == 0u || n >= sizeof item) {
      return 0;
    }
    memcpy(item, p, n);
    item[n] = '\0';
    p += n + (p[n] == ',' ? 1u : 0u);
    char *eq = strchr(item, '=');
    if (eq == NULL) {
      return 0;
    }
    *eq = '\0';
    if (!tptp_cfg_set(c, sine, item, eq + 1)) {
      return 0;
    }
  }
  return !(c->s2pl && c->lcm) && !(c->erd_off && c->vpp.erd) &&
         !((c->fdi || c->er) && !(c->vgen_explicit ? c->vgen : c->vorder)) &&
         !(c->fdi && !c->sup) &&
         !(c->ev_keep && c->ev) && !(c->urr_sym && c->urr != 3u) &&
         !(c->tfa_descent && c->tfa_fsine.tolerance) &&
         !(c->tf0_projection && (c->tfa_descent || c->tfa_fsine.tolerance)) &&
         !((c->tfa_descent || c->tf0_projection || c->tfa_fsine.tolerance) &&
           (c->formula_sine || c->sine >= 0 || c->vpp.ss)) &&
         !(c->lsd && c->select != CNF_SELECT_LOOKAHEAD_11 && c->select != CNF_SELECT_LOOKAHEAD_1011) &&
         !(c->bs_unit && (c->bs_off || c->fs_off)) &&
         !(c->sos_units && (!fof_vpp_sos_axioms(c) || vpp_active(&c->vpp))) &&
         !(c->vav_pick_fs && (c->avatar != 1u || c->vavatar != 1u || c->discount)) &&
         !((c->alpa || c->cn || c->add || c->vav_fsr || c->vav_thaw_fs || c->vav_queue) &&
           (c->avatar != 1u || c->vavatar != 1u)) &&
         !(c->vav_queue && !c->vorder) && !(c->add == 2u && !c->vav_queue) &&
         !(c->updr_off && c->vpp.updr) && !(c->lrs_joint == 2u && c->lrs != 1u) &&
         !(c->lftc_explicit && c->lrs != 1u) && !(c->lrs_horizon != 0.0f && c->lrs != 1u) &&
         !(c->lrs_weight_only && (c->lrs != 1u || !c->lrs_joint));
}

static int tptp_cfg_parse(const char *spec, FofPpCfg *c, AtpSineOptions *sine) {
  *c = (FofPpCfg){.name = "cfg", .sup = 1, .goal_tier = -1, .sine = -1, .share = 1.0};
  *sine = (AtpSineOptions){0};
  return tptp_cfg_edit(spec, c, sine);
}

// An in-process clausal lane by name, with changed fields as vamp-n10,tha=1.
// THVM_TPTP_LANE runs it alone over the whole wall.
static const FofPpCfg *tptp_lane_by_name(const char *name) {
  static FofPpCfg       spec_cfg;
  static AtpSineOptions spec_sine;
  if (strncmp(name, "cfg:", 4) == 0) {
    return tptp_cfg_parse(name + 4, &spec_cfg, &spec_sine) ? &spec_cfg : NULL;
  }
  size_t base = strcspn(name, ",");
  if (name[base] != '\0') {
    char plain[48];
    snprintf(plain, sizeof plain, "%.*s", (int)base, name);
    const FofPpCfg *lane = tptp_lane_by_name(plain);
    if (lane == NULL) {
      return NULL;
    }
    spec_cfg  = *lane;
    spec_sine = (AtpSineOptions){0};
    return tptp_cfg_edit(name + base + 1u, &spec_cfg, &spec_sine) ? &spec_cfg : NULL;
  }
  static const struct {
    const FofPpCfg *list;
    size_t          n;
  } LISTS[] = {
    {FOF_SUP_VAMP, sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0]},
    {FOF_SUP_VAMP_XTRA, sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0]},
    {FOF_SUP_SINE_XTRA, sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0]},
    {FOF_SUP_SINE_URR, sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0]},
    {FOF_SUP_VAMP_SINE, sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0]},
    {FOF_SUP_EPR, sizeof FOF_SUP_EPR / sizeof FOF_SUP_EPR[0]},
    {&TPTP_CFG_AV, 1u},
    {FOF_SUP_SCHEDULE, sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0]},
    {FOF_SUP_TFA_NOAX, sizeof FOF_SUP_TFA_NOAX / sizeof FOF_SUP_TFA_NOAX[0]},
    {&FOF_PREPASS, 1u},
    {&FOF_SUP_PREDICATES, 1u},
    {&TPTP_CFG_NEWCNF, 1u},
    {&TPTP_CFG_SINE_INC, 1u},
    {&TPTP_CFG_SINE_TGT, 1u},
    {&TPTP_CFG_UNFOLD, 1u},
    {&TPTP_CFG_LPO_SOS, 1u},
    {&TPTP_CFG_NET, 1u},
    {&TPTP_CFG_SINE_REV, 1u},
    {&TPTP_CFG_SINE_REV_SOS, 1u},
    {&TPTP_CFG_NATIVE_SOS, 1u},
    {&TPTP_CFG_NATIVE_S2A, 1u},
    {TPTP_FOF_FOCUS, sizeof TPTP_FOF_FOCUS / sizeof TPTP_FOF_FOCUS[0]},
    {TPTP_CNF_FOCUS, sizeof TPTP_CNF_FOCUS / sizeof TPTP_CNF_FOCUS[0]},
    {TPTP_VCASC_LANES, sizeof TPTP_VCASC_LANES / sizeof TPTP_VCASC_LANES[0]},
    {TPTP_VCASC2_LANES, sizeof TPTP_VCASC2_LANES / sizeof TPTP_VCASC2_LANES[0]},
    {TPTP_VS_LANES, sizeof TPTP_VS_LANES / sizeof TPTP_VS_LANES[0]},
    {TPTP_VT_LANES, sizeof TPTP_VT_LANES / sizeof TPTP_VT_LANES[0]},
    {TPTP_VORDER_DUAL_LANES, sizeof TPTP_VORDER_DUAL_LANES / sizeof TPTP_VORDER_DUAL_LANES[0]},
    {TPTP_TFA_VCASC_LANES, sizeof TPTP_TFA_VCASC_LANES / sizeof TPTP_TFA_VCASC_LANES[0]},
    {&TPTP_TFA_VCASC_LRS, 1u},
    {&TPTP_UEQ_AVATAR, 1u},
    {&TPTP_CFG_NOAX, 1u},
    {&TPTP_CFG_EP, 1u},
  };
  for (size_t l = 0; l < sizeof LISTS / sizeof LISTS[0]; l++) {
    for (size_t i = 0; i < LISTS[l].n; i++) {
      if (strcmp(LISTS[l].list[i].name, name) == 0) {
        return &LISTS[l].list[i];
      }
    }
  }
  return NULL;
}

// The first-order model search can keep a suspended grounding across a
// clausal pass. Let a short refutation preempt the full domain climb, but
// return the unused time to model search if the refutation fails.
static int tptp_run_slots(FolClause **clauses, const u8 *goals, int count, TptpSlots slots,
                          double wall, double deadline, TptpSolveOptions options, u64 heap_base);

// The main model search, from its suspended grounding when there is one. An interruption
// while building a partial grounding needs a clean restart. At a size or SAT checkpoint the
// builder retains its trail.
static int tptp_open_model(FolClause **clauses, int count, const char *pre, double end,
                           double deadline, u64 heap_base) {
  int model = g_fmb.resumable
                ? tptp_resume_fmb_slice_ex(pre, 0, end, deadline, heap_base, TPTP_FMB_MAIN)
                : tptp_run_fmb_slice_ex(clauses, count, pre, 0, end, deadline, heap_base,
                                         1, (FmbOptions){.start_n = 1u});
  if (model) {
    strcpy(g_tptp_winner, "fmb");
  }
  return model ? 2 : 0;
}

static int tptp_first_order_open(FolClause **clauses, const u8 *goals, int count,
                                 const char *pre, int epr, int focus, int cnf,
                                 double wall, double deadline, TptpSolveOptions options, u64 heap_base) {
  double start = cli_wall_now();
  double end   = fmin(deadline, start + fmin(3.5, 0.06 * wall));
  if (pre == NULL || count > 2000 || end <= start) {
    return tptp_run_fmb_slice_ex(clauses, count, pre, 0, end, deadline, heap_base,
                                  count <= 2000, (FmbOptions){.start_n = 1u}) ? 2 : 0;
  }
  double probe = fmin(end, start + fmin(0.020, 0.001 * wall));
  if (tptp_run_fmb_slice_ex(clauses, count, pre, 0, probe, deadline, heap_base,
                            1, (FmbOptions){.start_n = 1u, .probe = 1u})) {
    strcpy(g_tptp_winner, "fmb-small");
    return 2;
  }
  if (embedded_abort_requested()) {
    return 0;
  }
  int live = g_fmb.resumable || g_fmb_wall_stopped || cli_wall_now() >= probe;
  if (!epr) {
    double t0 = cli_wall_now();
    int    r  = tptp_run_slots(clauses, goals, count, (TptpSlots){TPTP_OPEN_SLOTS, cnf ? 1u : 2u},
                               wall, deadline, options, heap_base);
    if (r == 1 || embedded_abort_requested()) {
      return r;
    }
    if (g_tptp_load.on) {
      clauses   = *g_tptp_load.clauses;
      goals     = *g_tptp_load.goals;
      count     = *g_tptp_load.count;
      heap_base = *g_tptp_load.heap_base;
    }
    if (r == 2) {
      // The status is settled. Asked for a proof, prefer a finite model, which can be checked.
      if (g_cli_want_proof && live) {
        tptp_open_model(clauses, count, pre, cli_wall_now() + 0.25 * wall, deadline, heap_base);
      }
      return 2;
    }
    double spent = cli_wall_now() - t0;
    start += spent;
    end = fmin(deadline, end + spent);
  }
  // These strategies all use the current clause set. Each starts with
  // a fresh queue and the ordinary phase still runs after a failed probe.
  const struct {
    const FofPpCfg *lane;
    double share;
  } probes[] = {
    {epr ? &FOF_SUP_EPR[0] : &FOF_SUP_VAMP[0], 0.10},
    {&TPTP_VCASC_LANES[0], 0.075},
    {&TPTP_FOF_FOCUS[FOCUS_NEAR],  focus ? 0.06 : 0.0},
    {&TPTP_FOF_FOCUS[FOCUS_NEG],   focus ? 0.05 : 0.0},
    {&TPTP_FOF_FOCUS[FOCUS_ARITY], focus && count < 512 ? 0.045 : 0.0},
    {&TPTP_FOF_FOCUS[FOCUS_AGE],   focus && count >= 512 ? 0.045 : 0.0},
    {&TPTP_FOF_FOCUS[FOCUS_INC],   focus && count >= 512 ? 0.04 : 0.0},
    {&TPTP_VCASC_LANES[1], 0.04},
    {&TPTP_VCASC_LANES[2], 0.045},
    {&TPTP_CNF_FOCUS[CLAUSE_AGE],      cnf && count <= 256 ? 0.036 : 0.0},
    {&TPTP_CNF_FOCUS[CLAUSE_POSITIVE], cnf && count <= 64 ? 0.045 : 0.0},
    {&TPTP_CNF_FOCUS[CLAUSE_REVERSE],  cnf && count <= 64 ? 0.045 : 0.0},
    {&TPTP_CNF_FOCUS[CLAUSE_EXT],      cnf && count > 8 && count <= 256 ? 0.047 : 0.0},
    {&TPTP_CNF_FOCUS[CLAUSE_GROUND],   cnf && count > 8 && count <= 64 ? 0.112 : 0.0},
    {&TPTP_CNF_FOCUS[CLAUSE_TARGET],   cnf && count <= 16 ? 0.22 : 0.0},
  };
  double opening = cli_wall_now();
  const char *why = g_fof_claim_why;
  g_fof_claim_why = "only refutations preempt the finite-domain search";
  for (size_t j = 0u; j < sizeof probes / sizeof probes[0]; j++) {
    if (probes[j].share <= 0.0) {
      continue;
    }
    double cut = fmin(end, cli_wall_now() + probes[j].share * (end - start));
    if (tptp_run_loaded(clauses, goals, count, probes[j].lane, cut, deadline, options, heap_base) == 1) {
      g_fof_claim_why = why;
      return 1;
    }
  }
  g_fof_claim_why = why;
  if (!live || embedded_abort_requested()) {
    return 0;
  }
  end = fmin(deadline, end + cli_wall_now() - opening);
  return tptp_open_model(clauses, count, pre, end, deadline, heap_base);
}

typedef struct {
  int eq, pred, nonhorn, nonunit;
} TptpCnfInfo;

static TptpCnfInfo tptp_cnf_info(FolClause **clauses, int count) {
  TptpCnfInfo info = {0};
  for (int i = 0; i < count; i++) {
    FolClause *c = clauses[i];
    u32 pos = 0u;
    for (u32 j = 0u; c && j < c->n_lits; j++) {
      if (fol_atom_is_eq(c->lits[j].atom)) {
        info.eq = 1;
      } else {
        info.pred = 1;
      }
      pos += !c->lits[j].sign;
    }
    info.nonhorn |= pos > 1u;
    info.nonunit += c && c->n_lits > 1u;
    if (info.eq && info.pred && info.nonhorn && info.nonunit > 2) {
      break;
    }
  }
  return info;
}

// A fresh grounding opens the same size with a different assignment
// order. Never discard a model awaiting verification or a pending sort.
static u32 tptp_cnf_restart(TptpCnfInfo info, int count, const Fmb *saved) {
  if (count > 64 || !saved->resumable || saved->cur_n < 2u || saved->cur_n > 8u ||
      saved->resume_phase == FMB_RESUME_VERIFY || saved->resume_phase == FMB_RESUME_SORTS) {
    return 0u;
  }
  if (!info.eq && !info.nonhorn && saved->nopen) {
    return saved->cur_n;
  }
  if (info.eq && info.pred && info.nonhorn && saved->refuted_n >= 4u) {
    return 2u;
  }
  return 0u;
}

static int tptp_herbrand(FolClause **clauses, const u8 *goals, int count, double end,
                         double deadline, u64 heap_base) {
  // A lane before this one may have loaded the problem again.
  if (g_tptp_load.on) {
    clauses   = *g_tptp_load.clauses;
    goals     = *g_tptp_load.goals;
    count     = *g_tptp_load.count;
    heap_base = *g_tptp_load.heap_base;
  }
  double t0 = cli_wall_now();
  int    r  = herbrand_slice(clauses, goals, count, end, deadline, heap_base);
  if (r != 0) {
    strcpy(g_tptp_winner, "herbrand");
  }
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane herbrand               %.3f.. %.3f r=%d%s%s\n", t0 - g_tptp_t0,
            cli_wall_now() - g_tptp_t0, r, r == 0 && g_epr_why != NULL ? " " : "",
            r == 0 && g_epr_why != NULL ? g_epr_why : "");
  }
  return r;
}

static int tptp_run_slots(FolClause **clauses, const u8 *goals, int count, TptpSlots slots,
                          double wall, double deadline, TptpSolveOptions options, u64 heap_base) {
  for (size_t i = 0; i < slots.n; i++) {
    const char *lane = slots.v[i].lane;
    double      end  = cli_wall_now() + slots.v[i].sec * wall / 15.0;
    int         r;
    if (strcmp(lane, "herbrand") == 0) {
      tptp_phase_load(deadline);
      r = tptp_herbrand(clauses, goals, count, end, deadline, heap_base);
    } else {
      g_tptp_slot_setup = 0.01 * wall;
      r = tptp_run_cfg(clauses, goals, count, tptp_lane_by_name(lane), end, deadline, options, heap_base);
      g_tptp_slot_setup = 0.0;
    }
    if (r != 0) {
      return r;
    }
  }
  tptp_phase_load(deadline);
  return 0;
}

// A large EPR grounding can use most of the budget before superposition.
static int tptp_cnf_focus(FolClause **clauses, const u8 *goals, int count, int epr, TptpCnfInfo info,
                          double wall, double deadline, TptpSolveOptions options, u64 heap_base) {
  double now = cli_wall_now();
  double budget = fmin(deadline - now, fmin(24.0, wall));
  if (budget <= 0.0) {
    return 0;
  }
  if (epr) {
    return count < 4000 ? 0 : tptp_run_loaded(clauses, goals, count, &TPTP_CNF_FOCUS[CLAUSE_AGE],
                                             now + 0.047 * budget, deadline, options, heap_base);
  }
  // The opening probes could only refute. On nearly unit problems a
  // short complete saturation often settles satisfiability directly.
  if (count <= 8 && info.pred) {
    int r = tptp_run_loaded(clauses, goals, count, &TPTP_VCASC_LANES[2],
                            cli_wall_now() + 0.004 * budget, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  int near_unit = info.eq && count <= 2000 && info.nonunit <= 2;
  if (near_unit) {
    static const TptpSlot complete[] = {{"vamp-x-s10", 0.06f}, {"vamp-lpo-av", 0.15f}};
    int r = tptp_run_slots(clauses, goals, count, TPTP_SLOTS(complete), wall, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (near_unit ||
      (!info.eq && !info.nonhorn && count > 8 && count <= 64 && g_fmb.cur_n <= 3u)) {
    const FofPpCfg *sat = tptp_lane_by_name("vamp-sat");
    double share = count > 64 ? 0.053 : 0.012;
    int r = tptp_run_loaded(clauses, goals, count, sat, cli_wall_now() + share * budget,
                            deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  return 0;
}

// Count role fields in the expanded, comment-free source. This only
// selects a search order. The typed reader still checks every record.
static int tptp_thf_many_definitions(const char *text) {
  int count = 0;
  for (const char *p = text; *p; p++) {
    if (*p == '\'' || *p == '"') {
      p = tp_quote_end(p);
      if (!p) {
        return 0;
      }
    } else if (*p == ',') {
      const char *role = tp_skip_blank(p + 1);
      if (!strncmp(role, "definition", 10u) && *tp_skip_blank(role + 10) == ',' &&
          ++count >= 24) {
        return 1;
      }
    }
  }
  return 0;
}

// This encoding keeps the conjecture and may omit premises. It can
// certify only a refutation. All other outcomes require a full reload.
static int tptp_thf_project(TptpSolveOptions options, double end) {
  FolClause **clauses = NULL;
  u8 *goals = NULL;
  int count = 0;
  TptpLoad L = {.clauses = &clauses, .goals = &goals, .count = &count, .thf_projection = 1};
  char *pre = NULL;
  const char *early = NULL;
  if (!tptp_lane_try(&L, -1, -1, 0, (TptpInputPasses){0}, end, &pre, &early)) {
    return early && !strcmp(early, "Theorem") && g_cli_prepass_proof && g_cli_fof_conjecture;
  }
  embedded_free(pre);
  if (!g_cli_fof_conjecture || count < 1 || cli_wall_now() >= end) {
    return 0;
  }
  if (g_tptp_trace) {
    fprintf(stderr, "tptp THF first-order projection: %d clauses, %d definitions unfolded\n",
            count, g_th_nunfold);
  }
  // Keep the full encoding's time even when the projection saturates.
  static const struct {
    const char *name;
    double share;
  } probes[] = {
    {"vamp-lrg", 0.13},       {"vamp-n10", 0.12},     {"vamp-n10w", 0.10},
    {"vamp-sx-sossac", 0.07}, {"vamp-s-rev", 0.05},   {"vamp-s-urr", 0.15},
    {"vamp-sos-sac", 0.10},   {"vamp-urr", 0.05},     {"vamp-lpo-rev", 0.04},
    {"vamp-sx-s10", 0.04},    {"vamp-lpo-av", 0.04},  {"vamp-sat0", 0.05},
    {"vamp-lpo-sac", 0.03},   {"vamp-lpo", 0.03},
  };
  double rem = end - cli_wall_now();
  u64 heap_base = HEAP_NEXT;
  for (size_t j = 0; j < sizeof probes / sizeof probes[0]; j++) {
    double now = cli_wall_now();
    if (now >= end || embedded_abort_requested()) {
      break;
    }
    const FofPpCfg *lane = tptp_lane_by_name(probes[j].name);
    double cut = fmin(end, now + probes[j].share * rem);
    if (lane && tptp_run_cfg(clauses, goals, count, lane, cut, end, options, heap_base) == 1) {
      return g_cli_prepass_proof != NULL;
    }
  }
  return 0;
}

// The clausal phases of CNF inputs, tiny FOF inputs and those of 512 clauses or more.
static int tptp_clausal_phases(FolClause **clauses, const u8 *goals, int count, int is_fof, int focus,
                               int large_in, int huge_in, int has_inc, TptpCnfInfo info,
                               double wall, double deadline, TptpSolveOptions options, u64 heap_base) {
  int r;
  double rem = deadline - cli_wall_now();
  int fof_sine_first = (is_fof && count >= 4000) ? 1 : 0;
  int broad = focus && fof_sine_first;
  double initial = rem;
  if (fof_sine_first) {
    if (has_inc) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_INC,
                       cli_wall_now() + 0.16 * rem, deadline, options, heap_base);
      if (r != 0) {
        return r;
      }
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_URR,
                          sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0],
                          (broad ? 0.06 : 0.07) * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                          sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                          (broad ? 0.19 : 0.24) * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                        sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                        (broad ? 0.13 : fof_sine_first ? 0.16 : focus ? 0.233 :
                         !is_fof && count <= 64 && !info.eq && info.nonhorn ? 0.32 : 0.26) * rem,
                        deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  // A clausal opening can consume a quarter of the budget. Preserve
  // both discount groups when the early queues use their full slices.
  double base = is_fof ? rem : fmax(rem, fmin(24.0, wall));
  r = tptp_run_cfg_list(clauses, goals, count, TPTP_VCASC_LANES,
                        sizeof TPTP_VCASC_LANES / sizeof TPTP_VCASC_LANES[0],
                        0.11 * base, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  r = tptp_run_cfg_list(clauses, goals, count, TPTP_VCASC2_LANES,
                        sizeof TPTP_VCASC2_LANES / sizeof TPTP_VCASC2_LANES[0],
                        0.05 * base, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  if (focus) {
    // Reserve both short premise selections on large libraries. Even
    // when the early queues run to their limits, these must still run.
    const struct {
      const FofPpCfg *lane;
      double share;
    } passes[] = {
      {&TPTP_CFG_SINE_TGT, broad && large_in ? 0.035 : 0.0},
      {&TPTP_CFG_SINE_REV, broad && large_in ? 0.035 : 0.0},
      {&TPTP_FOF_FOCUS[FOCUS_SUPPORT], broad ? 0.030 : 0.014},
      {&TPTP_FOF_FOCUS[FOCUS_ACTIVE],  0.019},
      {&TPTP_FOF_FOCUS[FOCUS_SOS],     0.018},
      {&TPTP_FOF_FOCUS[FOCUS_LRS],     broad ? 0.011 : 0.0},
      {&TPTP_FOF_FOCUS[FOCUS_AGE],     broad ? 0.0 : 0.040},
      {&TPTP_FOF_FOCUS[FOCUS_QUEUE],   broad ? 0.058 : 0.078},
    };
    double before = cli_wall_now();
    for (size_t j = 0; j < sizeof passes / sizeof passes[0]; j++) {
      if (passes[j].share > 0) {
        r = tptp_run_loaded(clauses, goals, count, passes[j].lane,
                            cli_wall_now() + passes[j].share * rem, deadline, options, heap_base);
        if (r != 0) {
          return r;
        }
      }
    }
    if (!broad) {
      rem = fmax(0.0, rem - (cli_wall_now() - before));
    }
  }
  // Keep the short alternative-order passes at their original length.
  r = tptp_run_cfg_list(clauses, goals, count, TPTP_VORDER_DUAL_LANES,
                        sizeof TPTP_VORDER_DUAL_LANES / sizeof TPTP_VORDER_DUAL_LANES[0],
                        0.022 * initial, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_SINE,
                        sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0],
                        0.08 * rem, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  // Paid from TPTP_CFG_LPO_SOS, which proved no FOF problem in a traced run
  // of 3557 FOF/MIX problems, and on large FOF from SINE_TGT and SINE_REV.
  if (is_fof) {
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_EPR_LANES,
                          sizeof TPTP_EPR_LANES / sizeof TPTP_EPR_LANES[0],
                          0.03 * initial, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!fof_sine_first) {
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_URR,
                          sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0],
                          0.04 * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!broad && large_in && is_fof) {
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_TGT,
                     cli_wall_now() + 0.035 * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!fof_sine_first && has_inc && is_fof) {
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_INC,
                     cli_wall_now() + (focus ? 0.055 : 0.10) * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!fof_sine_first && (large_in || (is_fof && count > 20))) {
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                          sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                          (focus ? 0.15 : 0.12) * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!huge_in && is_fof) {
    double budget = focus ? 0.032 * wall : 0.04 * rem;
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_UNFOLD,
                     cli_wall_now() + budget, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!is_fof) {
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_LPO_SOS,
                     cli_wall_now() + 0.035 * rem, deadline, options, heap_base);
    if (r != 0) {
      return r;
    }
  }
  if (!broad && large_in) {
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_REV,
                     cli_wall_now() + (is_fof ? 0.035 : 0.05) * rem, deadline, options,
                     heap_base);
    if (r != 0) {
      return r;
    }
  }
  r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_REV_SOS,
                   cli_wall_now() + 0.06 * rem, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                        sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                        (large_in ? 0.02 : 0.035) * rem, deadline, options, heap_base);
  if (r != 0) {
    return r;
  }
  return tptp_run_cfg(clauses, goals, count, &TPTP_CFG_AV,
                      cli_wall_now() + 0.015 * rem, deadline, options, heap_base);
}

static const char *tptp_solve(const char *text, double deadline, TptpSolveOptions options) {
  strcpy(g_tptp_winner, "preprocessing");
  g_tptp_load  = (TptpLoad){0};
  g_tptp_t0    = cli_wall_now();
  g_tptp_trace = getenv("THVM_TPTP_TRACE") != NULL;
  const TptpUeqSource *ueq = options.expanded_ueq;
  char *raw_pre;
  if (ueq != NULL) {
    // The scheduler already expanded and classified this input. Unquoting
    // and name shortening may change it, so each attempt owns a copy.
    raw_pre = embedded_strdup(text);
    if (raw_pre == NULL) {
      tp_giveup("out of memory copying the prepared UEQ problem");
    }
    tptp_restore_records(ueq->in_main, ueq->nrec, ueq->has_inc);
    g_tp_text_pruned = ueq->pruned;
  } else {
    raw_pre = tp_preprocess(g_cli_probpath, text);
  }
  cli_fe_check("TPTP preprocessing");
  int has_inc  = g_tp_has_inc;
  size_t rlen  = strlen(raw_pre);
  int huge_in  = (rlen >= 262144u) ? 1 : 0;
  int is_thf   = ueq == NULL && thf_has_record(raw_pre);
  int is_tff   = ueq == NULL && !is_thf && tff_has_record(raw_pre);
  if (is_tff) {
    raw_pre = tff_arity_split(raw_pre);
  }
  int is_tfa   = is_tff && (tp_raw_marker(raw_pre, "$int") ||
                            tp_raw_marker(raw_pre, "$rat") ||
                            tp_raw_marker(raw_pre, "$real"));
  int is_tf1   = is_tff && !is_tfa && tp_raw_marker(raw_pre, "!>");
  int is_tf0   = is_tff && !is_tfa && !is_tf1;
  int is_fof   = ueq == NULL && !is_thf && !is_tff && tp_raw_marker(raw_pre, "fof(");
  int is_ueq   = ueq != NULL || (!is_thf && !is_tff && !tp_needs_clausal(raw_pre));

  FofRelevance relevance = options.relevance;
  int ranked = relevance.sine != NULL || relevance.mepo_limit > 0;
  int use_portfolio = options.strategy == TPTP_STRATEGY_DEFAULT && !ranked &&
                      options.completion == NULL && options.tfa_axioms == 0u &&
                      options.tff_guards == 0u;
  // A lane whose input passes or clausifier differ from the phase's reloads the problem from
  // this copy (tptp_run_cfg); without it such a lane does not run.
  if (use_portfolio && (is_tf0 || is_tfa || is_thf || (!is_tff && rlen < 524288u))) {
    g_tptp_raw_pre = tptp_sys_strdup(raw_pre);
    g_tptp_raw_has_inc = g_tp_has_inc;
    g_tptp_raw_nrec = 0u;
    if (g_tp_rec_in_main != NULL && g_tp_nrec_main > 0u) {
      g_tptp_raw_in_main = tptp_sys_memdup(g_tp_rec_in_main, g_tp_nrec_main);
      g_tptp_raw_nrec = g_tptp_raw_in_main != NULL ? g_tp_nrec_main : 0u;
    }
  }

  char *pre = raw_pre;
  g_tff_sort_guards = (int)options.tff_guards;
  g_thf_comprehension = (int)options.thf_comp;
  g_thf_partial = 0;
  g_thf_abstractions = 0;
  // THVM_TPTP_LANE: a lane with its own clausifier loads the problem its way.
  const char *only = getenv("THVM_TPTP_LANE");
  int horn_wm = only != NULL && strcmp(only, "horn-wm") == 0;
  if (horn_wm && (!use_portfolio || is_thf || is_tff || is_fof || is_ueq ||
                  g_tptp_ueq_lane != NULL)) {
    embedded_free(pre);
    return "Error";
  }
  TptpFmbLane fmb;
  int projections = 0;
  int is_fmb = tptp_fmb_parse(only, &fmb);
  if (is_fmb < 0 || (fmb.function && (!use_portfolio || is_tfa || is_tf1 || is_thf))) {
    embedded_free(pre);
    return "Error";
  }
  const FofPpCfg *only_lane = only != NULL && *only != '\0' && !is_fmb && !horn_wm
                                ? tptp_lane_by_name(only) : NULL;
  // Search is many-sorted; the finite models of TF0 are built over tags.
  if (use_portfolio && !is_fmb && (is_tfa || (is_tf0 && only_lane != NULL))) {
    g_tff_sort_guards = only_lane == NULL || only_lane->sorts == 0 ? 2 : only_lane->sorts - 1;
  }
  // Reject malformed settings before a decision pass can bypass the lane.
  if (only != NULL && !strncmp(only, "cfg:", 4) && only_lane == NULL) {
    embedded_free(pre);
    return "Error";
  }
  int isolated_default = options.strategy == TPTP_STRATEGY_DEFAULT && !ranked &&
                         options.completion == NULL;
  int only_tfa = is_tfa && isolated_default;
  int arithmetic_lane = only_lane != NULL && (only_lane->int_bijection || only_lane->tfa_simple ||
                                             only_lane->tfa_iff || only_lane->tfa_descent);
  if (only_lane != NULL && only_lane->tf0_projection) {
    if (!is_tf0 || !isolated_default || arithmetic_lane) {
      embedded_free(pre);
      return "Error";
    }
    relevance.tf0_projection = 1;
  }
  // Select before erasing sorts, but keep the caller's isolated search
  // configuration instead of routing this through the ranked strategy.
  if (only_lane != NULL && (arithmetic_lane || only_lane->tfa_fsine.tolerance != 0.0f)) {
    int typed_sine = (is_tf0 || is_tf1) && isolated_default && !arithmetic_lane;
    if ((!only_tfa && !typed_sine) || (is_tfa && tp_raw_marker(raw_pre, "!>"))) {
      embedded_free(pre);
      return "Error";
    }
    relevance.int_bijection = only_lane->int_bijection;
    relevance.tfa_simple = only_lane->tfa_simple;
    relevance.tfa_descent = only_lane->tfa_descent;
    relevance.tfa_iff = only_lane->tfa_iff;
    if (only_lane->tfa_fsine.tolerance != 0.0f) {
      relevance.sine = &only_lane->tfa_fsine;
      relevance.gtg = only_lane->gtg;
      relevance.gtgl = fof_gtg_limit(only_lane);
    }
  }
  g_tfa_axiom_mode = tptp_lane_tfa_axioms(only_lane, only_tfa, (int)options.tfa_axioms);
  int load_nm = options.naming_threshold, load_cnf = -1;
  tptp_lane_want(only_lane, &load_nm, &load_cnf);
  if (is_fmb && (fmb.cnf || fmb.nm >= 0)) {
    load_cnf = fmb.cnf ? (int)fmb.cnf - 1 : FOF_CNF_NAMING;
    load_nm = fmb.nm >= 0 ? fmb.nm : 8;
  }
  double remaining = deadline - cli_wall_now();
  const HolCfg *hol_only = is_thf && only != NULL ? hol_lane_by_name(only) : NULL;
  if (hol_only != NULL) {
    const char *status = hol_run_cfg(hol_problem(pre, deadline), hol_only, deadline);
    embedded_free(pre);
    return status != NULL ? status : cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }
  int thf_auto = is_thf && use_portfolio && g_tptp_raw_pre && (!only || !*only) &&
      !options.thf_comp && !options.fsr && !options.sos && !options.order &&
      load_nm < 0 && remaining >= 1.0 && !getenv("THVM_ATP_THF_PARTIAL") &&
      !getenv("THVM_ATP_THF_COMP") && !getenv("THVM_ATP_THF_COMPREHENSION") &&
      !getenv("THVM_ATP_THF_ABSTRACTIONS");
  int hol_auto = thf_auto && hol_wanted();
  if (hol_auto) {
    const char *status = hol_run_round(HOL_OPENING, pre, remaining, deadline);
    if (status != NULL) {
      embedded_free(pre);
      return status;
    }
  }
  if (thf_auto && rlen <= THW_BYTES && !g_tp_text_pruned && thw_path(g_cli_probpath) &&
      strlen(text) <= THW_BYTES) {
    double previous = g_cli_fe_deadline;
    double end = fmin(deadline, cli_wall_now() + fmin(0.18, 0.02 * remaining));
    g_cli_fe_deadline = end;
    int model = 0, counter = 0;
    char *result = thf_direct(text, g_cli_probpath, &model, &counter);
    g_cli_fe_deadline = previous;
    if (result && cli_wall_now() < end && !embedded_abort_requested()) {
      g_cli_prepass_proof = result;
      g_cli_fof_conjecture = !model || counter;
      g_cli_thf = 1;
      strcpy(g_tptp_winner, model ? "thf-model" : "thf-witness");
      if (g_tptp_trace) {
        fprintf(stderr, "tptp THF %s\n", model ? "finite model checked on original input"
                                                : "witness checked by normalization");
      }
      embedded_free(pre);
      return !model ? "Theorem" : counter ? "CounterSatisfiable" : "Satisfiable";
    }
    embedded_free(result);
  }
  if (thf_auto && tptp_thf_many_definitions(pre)) {
    double end = fmin(deadline, cli_wall_now() + fmin(0.9, 0.055 * remaining));
    if (tptp_thf_project(options, end)) {
      return "Theorem";
    }
    if (cli_wall_now() >= deadline || embedded_abort_requested()) {
      return "Timeout";
    }
    if (g_tptp_trace) {
      fprintf(stderr, "tptp THF restore after first-order projection\n");
    }
    strcpy(g_tptp_winner, "preprocessing");
    tptp_reload_start(g_tptp_raw_pre, deadline);
    pre = embedded_strdup(g_tptp_raw_pre);
    if (!pre) {
      return "ResourceOut";
    }
  }
  g_fof_nm_override = load_nm;
  g_fof_cnf_override = load_cnf;
  g_fof_erd_off = fmb.erd_off || (only_lane != NULL && !is_thf &&
                                  (only_lane->erd_off || only_lane->vpp.erd));
  g_fof_updr_off = fmb.updr_off || (only_lane != NULL && only_lane->updr_off);
#ifdef THVM_TPTP_EMBEDDED
  // The default schedule on arithmetic tries the decision (tff_valid.c) for a
  // moment and with its full time at the first reload: what it proves mostly
  // takes under 0.5 s, and where it fails it uses all it gets.
  double decide_sec = fmin(2.0, fmax(0.2, 0.16 * (deadline - cli_wall_now())));
  tv_emb_memo_reset(is_tfa && use_portfolio ? 0.25 * decide_sec : decide_sec);
#endif
  if (is_thf) {
    g_tp_has_inc = 0;
    pre = thf_encode(pre);
    if (g_cli_thf_trivial_sat) {
      embedded_free(pre);
      return "Satisfiable";
    }
  } else if (is_tff) {
    g_tp_has_inc = 0;
    pre = tff_erase_mode(pre, relevance, fmb.function ? &projections : NULL);
    if (only_lane && only_lane->tfa_fsine.tolerance && g_cli_tf1 && g_cli_tfa) {
      embedded_free(pre);
      return "Error";
    }
    if (g_cli_tfa_trivial_sat) {
      embedded_free(pre);
      return g_cli_tfa_trivial_sat == 2 ? "CounterSatisfiable" : "Satisfiable";
    }
    if (g_cli_relevance_ranked && *pre == '\0') {
      embedded_free(pre);
      return "GaveUp";
    }
  }
  cli_fe_check("TPTP translation");
  if (g_cli_prepass_proof != NULL) {
    embedded_free(pre);
    return "Theorem";
  }
  pre = tp_unquote_names(pre);
  tp_shorten_names(pre);

  FolClause **clauses;
  u8 *goals;
  int count;
  tp_fof_load_raw(NULL, pre, &clauses, &goals, &count);
  if (horn_wm && (count <= 0 || !tptp_is_horn(clauses, count))) {
    g_cli_prepass_proof = NULL;
    embedded_free(pre);
    return "GaveUp";
  }
  if (g_tptp_trace && relevance.tf0_projection) {
    fprintf(stderr, "tptp load tf0_projection=1 pruned=%d\n", g_cli_relevance_pruned);
  }
  if (g_tptp_trace && only_lane != NULL && only_lane->tfa_fsine.tolerance != 0.0f) {
    fprintf(stderr, "tptp load tfa_fsine=%.9g/%u/%u/0 pruned=%d integer_only=%u\n",
            relevance.sine->tolerance, relevance.sine->depth, relevance.sine->generality,
            g_cli_relevance_pruned, (unsigned)g_fol_ar_hooks.integer_only);
  }
  if (g_fmb_positive_sat) {
    embedded_free(pre);
    return "Satisfiable";
  }
  if (!is_ueq && !is_tff && count > 0) {
    int all_ueq = 1;
    for (int i = 0; i < count; i++) {
      if (clauses[i] == NULL || clauses[i]->n_lits != 1u ||
          !fol_atom_is_eq(clauses[i]->lits[0].atom)) {
        all_ueq = 0;
        break;
      }
    }
    if (all_ueq) {
      is_ueq = 1;
      if (g_tptp_trace) {
        fprintf(stderr, "tptp: %d clause(s), all unit equations: the UEQ portfolio\n", count);
      }
    }
  }
  const char *proved = g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
  if (g_cli_fof_trivial) {
    embedded_free(pre);
    if (projections) {
      // The projection is for model search only. There is no proof lift.
      g_cli_prepass_proof = NULL;
      return "GaveUp";
    }
    return g_cli_prepass_proof != NULL ? proved : "GaveUp";
  }
  if (horn_wm) {
    // The usual clausal tail's ifeq encoding and completion, with the full wall.
    embedded_free(pre);
    return tptp_ueq_tail_lane(clauses, goals, count, deadline, &TPTP_UEQ_WM);
  }
  if (options.completion != NULL) {
    embedded_free(pre);
    return tptp_completion(clauses, goals, count, deadline, options.completion);
  }

  if (options.strategy == TPTP_STRATEGY_FINITE_MODEL) {
    u64 heap_base = HEAP_NEXT;
    if (!is_tfa && !is_tf1 && !is_thf && !g_te_native_neq &&
        fof_one_elt_sat(clauses, count) == 1 && fof_one_elt_claim_embedded(pre)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    int claimed = tptp_run_fmb_slice(clauses, count, pre, is_tf0, deadline, deadline, heap_base);
    embedded_free(pre);
    if (claimed) {
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  if (options.strategy != TPTP_STRATEGY_DEFAULT || ranked) {
    embedded_free(pre);
    g_cli_main_t0 = cli_wall_now();
    g_cli_wall_sec = deadline - g_cli_main_t0;
    int result;
    if (options.strategy == TPTP_STRATEGY_DEFAULT) {
      result = fof_relevance_run(clauses, goals, count, relevance, options.fsr, options.sos, options.order);
    } else {
      FofPpCfg cfg = options.strategy == TPTP_STRATEGY_RESOLUTION ? FOF_PREPASS :
                     options.strategy == TPTP_STRATEGY_GOAL_PREDICATES ? FOF_SUP_PREDICATES :
                     FOF_SUP_SINE;
      if (options.strategy == TPTP_STRATEGY_SUPERPOSITION) {
        cfg.name = "sup";
        cfg.input_eq_resolution = 0u;
      }
      if (ranked && !g_cli_relevance_ranked) {
        cfg.formula_sine = relevance.sine;
        cfg.formula_mepo = relevance.mepo_limit;
      }
      if (ranked) {
        cfg.sine = -1;
      }
      if (options.select >= 0) {
        cfg.select = options.select;
      }
      if (options.avatar >= 0) {
        cfg.avatar = options.avatar;
      }
      if (options.sac) {
        cfg.sac = 1u;
      }
      if (options.tgt) {
        cfg.tgt = 1u;
      }
      if (options.unfold_defs) {
        cfg.unfold_defs = 1u;
      }
      if (options.lrs) {
        cfg.lrs = 1;
      }
      if (options.discount_override > 0u) {
        cfg.discount = options.discount_override == 2u ? 1 : 0;
      }
      if (options.bsr) {
        cfg.bsr = 1u;
      }
      if (options.urr > 0u) {
        cfg.urr = options.urr;
      }
      if (options.der) {
        cfg.der = 1u;
      }
      if (options.cond) {
        cfg.cond = 1u;
      }
      if (options.bce) {
        cfg.bce = 1u;
      }
      if (options.no_br) {
        cfg.no_br = 1u;
      }
      if (options.rev_pol) {
        cfg.rev_pol = 1u;
      }
      if (options.kws > 0u) {
        cfg.kws = options.kws;
      }
      if (options.age_depth) {
        cfg.age_depth = 1u;
      }
      if (options.fd_mode > 0u) {
        cfg.fd_mode = options.fd_mode;
      }
      if (options.bd_mode > 0u) {
        cfg.bd_mode = options.bd_mode;
      }
      if (options.fgj) {
        cfg.fgj = 1u;
      }
      if (options.nwc10 > 0u) {
        cfg.nwc100 = 10u * options.nwc10;
      }
      if (options.goal_tier_mode > 0u) {
        cfg.goal_tier = options.goal_tier_mode == 1u ? 0 : 1;
      }
      if (options.s2a > 0u) {
        cfg.s2a = (long)options.s2a;
      }
      if (options.slsq > 0u) {
        cfg.slsq = options.slsq;
      }
      if (options.awr_age > 0u || options.awr_wt > 0u) {
        cfg.awr_age = options.awr_age;
        cfg.awr_wt = options.awr_wt;
      }
      cfg.fsr = options.fsr;
      cfg.sos = options.sos;
      fof_apply_order(&cfg, options.order);
      result = fof_clausal_prepass(clauses, goals, count, &cfg);
    }
    if (result == 1 && g_cli_prepass_proof != NULL) {
      return proved;
    }
    if (result == 2) {
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  double t0 = cli_wall_now();
  double wall = deadline - t0;
  u64 heap_base = HEAP_NEXT;
  int r = 0;
  if (g_tptp_trace) {
    if (load_cnf >= 0) {
      fprintf(stderr, "tptp load cnf=%d nm=%u %.3f s, %d clause(s)\n",
              load_cnf + 1, fof_naming_threshold(), t0 - g_tptp_t0, count);
    } else {
      fprintf(stderr, "tptp load %.3f s, %d clause(s)\n", t0 - g_tptp_t0, count);
    }
    if (only_tfa && only_lane != NULL && only_lane->tha != 0u) {
      fprintf(stderr, "tptp load tfa_axioms=%d, %d clause(s)\n", g_tfa_axiom_mode, count);
    }
  }
  g_tptp_load.heap_base = &heap_base;
  tptp_load_note(&clauses, &goals, &count, &pre, is_thf, is_tff, (int)options.tfa_axioms,
                 g_tff_sort_guards, load_nm, load_cnf, relevance);

  if (only != NULL && *only != '\0') {
    if (is_fmb) {
      if (fmb.function && fmb_trace()) {
        fprintf(stderr, "fmb adjust function projections %d uniform 1\n", projections);
      }
      FmbOptions opts = {.start_n = fmb.start_n, .uniform_only = fmb.function, .declared = fmb.group,
                         .frontend = fmb.cnf || fmb.nm >= 0 || fmb.erd_off || fmb.updr_off,
                         .binary_cells = fmb.binary_cells, .ratio10 = fmb.ratio10};
      int claimed = tptp_run_fmb_slice_ex(clauses, count, pre, is_tf0, deadline, deadline,
                                          heap_base, 0, opts);
      embedded_free(pre);
      return claimed ? (g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable") : "Timeout";
    }
    embedded_free(pre);
    if (strcmp(only, "herbrand") == 0) {
      r = tptp_herbrand(clauses, goals, count, deadline, deadline, heap_base);
      return r == 1 ? tptp_status_from_r(r) : cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    if (only_lane == NULL) {
      return "Error";
    }
    r = tptp_run_cfg(clauses, goals, count, only_lane, deadline, deadline, options, heap_base);
    return r != 0 ? tptp_status_from_r(r) : "Timeout";
  }

  int cnf = use_portfolio && !is_fof && !is_ueq && !is_tff && !is_thf &&
            !options.fsr && !options.sos && !options.classic_order && !options.order &&
            options.naming_threshold < 0 && wall >= 2.0;
  if (!is_tff && !is_thf && !options.fsr && !options.sos && options.order == NULL &&
      g_tptp_ueq_lane == NULL && (g_tptp_slices == NULL || g_tptp_dispatch.start)) {
    static const struct {
      const char *name;
      double max, fraction;
      int (*prove)(FolClause **, int, double);
    } direct[] = {
      {"isolated", 0.15, 0.015, isolated},
      {"fixed-point", 0.09, 0.01, fixed_point},
      {"horn-detachment", 1.0, 0.06, det_horn},
      {"ground-join", 0.35, 0.025, ground_join}
    };
    for (u32 j = 0u; j < sizeof direct / sizeof direct[0]; j++) {
      if (is_ueq && (direct[j].prove != isolated || !g_tp_nren)) {
        continue;
      }
      double start = cli_wall_now();
      double slice = cnf && direct[j].prove == det_horn ? fmin(1.3, 0.082 * wall) :
                     fmin(direct[j].max, direct[j].fraction * wall);
      r = direct[j].prove(clauses, count, fmin(deadline, start + slice));
      HEAP_NEXT = heap_base;
      if (g_tptp_trace && r >= 0) {
        fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", direct[j].name,
                start - g_tptp_t0, cli_wall_now() - g_tptp_t0, r);
      }
      if (r > 0) {
        strcpy(g_tptp_winner, direct[j].name);
        embedded_free(pre);
        return tptp_status_from_r(1);
      }
    }
  }

  // --- 1. Pure UEQ portfolio (in-process CASC UEQ schedule + resumable FMB + sup fallback) ---
  if (is_ueq && options.fsr == 0 && options.sos == 0 && options.order == NULL) {
    if (fof_one_elt_sat(clauses, count) == 1 && fof_one_elt_claim_embedded(pre)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    g_tptp_load.unit_input = (u8)fmb_unit_input(count);
    LatSat lat = {0};
    u32 lat_op[2];
    int lat_only = g_tptp_ueq_lane != NULL && strcmp(g_tptp_ueq_lane, "lattice") == 0;
    int order_only = g_tptp_ueq_lane != NULL && strcmp(g_tptp_ueq_lane, "lattice-order") == 0;
    int lattice = (g_tptp_ueq_lane == NULL || lat_only || order_only) && fmb_lat_signature(clauses, count, lat_op);
    double lat_cap = lat_only ? wall : fmin(0.25, 0.008 * wall);
    int launch = g_tptp_dispatch.start != NULL;
    static const struct {
      const char *name;
      int (*prove)(FolClause **, int, double);
    } unit[] = {
      {"detachment", detachment},
      {"relation-order", relation_order},
      {"constructor", constructor_search}
    };
    for (u32 j = 0u; j < sizeof unit / sizeof unit[0]; j++) {
      int selected = g_tptp_ueq_lane != NULL;
      if (selected && strcmp(g_tptp_ueq_lane, unit[j].name)) {
        continue;
      }
      if (g_tptp_load.unit_input && (g_tptp_slices == NULL || launch)) {
        double start = cli_wall_now();
        double cap = selected ? wall : fmin(0.20, 0.008 * wall);
        int ok = unit[j].prove(clauses, count, fmin(deadline, start + cap));
        HEAP_NEXT = heap_base;
        if (g_tptp_trace && ok >= 0) {
          fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", unit[j].name,
                  start - g_tptp_t0, cli_wall_now() - g_tptp_t0, ok);
        }
        if (ok > 0) {
          strcpy(g_tptp_winner, unit[j].name);
          embedded_free(pre);
          return g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
        }
      }
      if (selected) {
        embedded_free(pre);
        return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
      }
    }
    int action_only = g_tptp_ueq_lane != NULL && strcmp(g_tptp_ueq_lane, "action") == 0;
    if ((g_tptp_ueq_lane == NULL || action_only) && !lattice && (g_tptp_slices == NULL || launch)) {
      double start = cli_wall_now();
      double cap = action_only ? wall : fmin(0.25, 0.008 * wall);
      int ok = fmb_action(clauses, count, pre, fmin(deadline, start + cap));
      HEAP_NEXT = heap_base;
      if (g_tptp_trace && ok >= 0) {
        fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "action",
                start - g_tptp_t0, cli_wall_now() - g_tptp_t0, ok);
      }
      if (ok > 0) {
        strcpy(g_tptp_winner, "action");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    if (action_only) {
      embedded_free(pre);
      return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    int q_only = g_tptp_ueq_lane != NULL && strcmp(g_tptp_ueq_lane, "quasigroup") == 0;
    if ((g_tptp_ueq_lane == NULL || q_only) && !lattice && (g_tptp_slices == NULL || launch)) {
      double start = cli_wall_now();
      double cap = q_only ? wall : fmin(0.35, 0.015 * wall);
      double check = q_only ? wall : fmin(1.5, 0.12 * wall);
      int ok = fmb_quasigroup(clauses, count, pre, fmin(deadline, start + cap),
                              fmin(deadline, start + check));
      HEAP_NEXT = heap_base;
      if (g_tptp_trace && ok >= 0) {
        fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "quasigroup",
                start - g_tptp_t0, cli_wall_now() - g_tptp_t0, ok);
      }
      if (ok > 0) {
        strcpy(g_tptp_winner, "quasigroup");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    if (q_only) {
      embedded_free(pre);
      return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    if ((g_tptp_ueq_lane == NULL || order_only) && lattice && g_tptp_load.unit_input &&
        (g_tptp_slices == NULL || launch)) {
      double start = cli_wall_now();
      double cap = order_only ? wall : fmin(0.20, 0.008 * wall);
      int ok = lattice_order(clauses, count, lat_op, fmin(deadline, start + cap));
      if (g_tptp_trace) {
        fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "lattice-order",
                start - g_tptp_t0, cli_wall_now() - g_tptp_t0, ok);
      }
      if (ok) {
        strcpy(g_tptp_winner, "lattice-order");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
      }
    }
    if (order_only) {
      embedded_free(pre);
      return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    if (lattice && (g_tptp_slices == NULL || launch)) {
      double start = cli_wall_now();
      int ok = fmb_lattice(clauses, count, pre, lat_op, &lat, fmin(deadline, start + lat_cap));
      if (lat_only || !g_tptp_load.unit_input) {
        fmb_lat_release(&lat);
      }
      HEAP_NEXT = heap_base;
      if (g_tptp_trace) {
        fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "lattice",
                start - g_tptp_t0, cli_wall_now() - g_tptp_t0, ok);
      }
      if (ok) {
        strcpy(g_tptp_winner, "lattice");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    if (lat_only) {
      embedded_free(pre);
      return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    // kws-prec and its two variants run alone by name; entry 28 of
    // Vampire's schedule took kws-prec's step.
    if (g_tptp_ueq_lane != NULL && (strcmp(g_tptp_ueq_lane, "kws-prec") == 0 ||
                                   strcmp(g_tptp_ueq_lane, "kws-prec-lrs") == 0 ||
                                   strcmp(g_tptp_ueq_lane, "kws-prec-kmz") == 0)) {
      TptpUeqLane lane = TPTP_UEQ_KWS_PREC;
      lane.name = g_tptp_ueq_lane;
      if (strcmp(lane.name, "kws-prec-kmz") == 0) {
        lane.kmz = PR_KMZ_NONCONSTANT;
      } else if (strcmp(lane.name, "kws-prec-lrs") == 0) {
        lane.lrs_lpd = 1u;
        lane.lrs_lwlo = 1u;
      }
      const char *status = tptp_ueq_run_lane(1, clauses, goals, count, deadline, &lane);
      if (getenv("THVM_ATP_VERBOSE") != NULL) {
        fprintf(stderr, "TPTP: ueq lane %s %s %.2fs\n", lane.name, status, cli_wall_now() - t0);
      }
      embedded_free(pre);
      return status;
    }
    static const FofPpCfg TPTP_UEQ_CLAUSAL[] = {
      {.name = "ueq-kbo-tgt", .select = CNF_SELECT_NONE, .avatar = 0, .sup = 1,
       .discount = 1, .tgt = 1, .fgj = 1, .bd_mode = 1,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 0.34},
      {.name = "ueq-lpo-tgt", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
       .discount = 1, .lpo = 1, .sp = FOF_SP_ARITY, .tgt = 1, .nwc100 = 120u, .bd_mode = 0,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 6, .goal_tier = -1, .sine = -1, .share = 0.22},
      {.name = "ueq-lpo-1024", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sup = 1,
       .discount = 1, .lpo = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .bd_mode = 1,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 0.24},
      {.name = "ueq-lpo-arity", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
       .discount = 1, .lrs = 1, .lpo = 1, .sp = FOF_SP_ARITY,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 32, .goal_tier = -1, .sine = -1, .share = 0.12},
      {.name = "ueq-kbo-fgj", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
       .discount = 1, .sp = FOF_SP_ARITY, .fgj = 1,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.08},
    };
    // Short probes run before the long searches. A named lane runs
    // once with its whole wall, even when it also has a probe.
    // The SAT schedule's dis+10_1_sp=arity uses ground joinability.
    // Keep only the congruence case so saturation can certify a model.
    static const FofPpCfg guarded = {
      .name = "ueq-guarded", .select = CNF_SELECT_VAMP_10, .sup = 1, .discount = 1,
      .sp = FOF_SP_ARITY, .der = 1, .age_depth = 1, .bd_mode = 2, .unfold_defs = 1,
      .vorder = 1, .hyp_assume = 1, .drc = 1, .bs_off = 1, .fsr = 1,
      .context_subsumption = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1
    };
    int has_guard = 0;
    for (int i = 0; i < count && !has_guard; i++) {
      const FolClause *c = clauses[i];
      has_guard = c != NULL && c->n_lits == 1u && fol_atom_is_eq(c->lits[0].atom) &&
                  fmb_conditional_axiom(c) != UINT32_MAX;
    }
    enum { UEQ_MAIN, UEQ_PROBE, UEQ_FMB, UEQ_GUARD, UEQ_SINGLE, UEQ_SMALL, UEQ_ABSORB,
           UEQ_SPLIT, UEQ_CONDITIONAL, UEQ_SINE, UEQ_LARGE_PROBE, UEQ_REGULAR_PROBE };
    // Five strategies share one slot. Classify the original input
    // before any strategy can reload it with different preprocessing.
    const int large_sine = count > 600 && g_tptp_load.unit_input;
    UeqGuess guess = g_tptp_ueq_lane == NULL ? tptp_ueq_guess(clauses, goals, count) : UEQ_GUESS_NONE;
    size_t n_follow = sizeof TPTP_UEQ_FOLLOW / sizeof TPTP_UEQ_FOLLOW[0];
    // Move the final search forward only when it gets a full slot.
    if (guess == UEQ_GUESS_BEFORE || guess == UEQ_GUESS_AFTER) {
      n_follow = UEQ_39;
    }
    const int enabled[] = {
      [UEQ_MAIN] = 1, [UEQ_PROBE] = 1, [UEQ_FMB] = 1, [UEQ_GUARD] = has_guard,
      [UEQ_SINE] = large_sine, [UEQ_LARGE_PROBE] = large_sine, [UEQ_REGULAR_PROBE] = !large_sine,
      [UEQ_SINGLE] = count == 2, [UEQ_SMALL] = count == 3 && !lattice,
      [UEQ_ABSORB] = lattice, [UEQ_SPLIT] = count > 3 && !lattice && !has_guard,
      [UEQ_CONDITIONAL] = count > 3 && !lattice && has_guard
    };
    typedef struct {
      const TptpUeqLane *lane;
      const FofPpCfg    *cfg;
      double             frac;
      int                kind;
    } UeqStep;
    double lpo = has_guard && !large_sine ? 0.075 : guess == UEQ_GUESS_LPO ? 0.040 : 0.012;
    // Keep the same planning horizon on both sides of entry 28.
    double before = guess == UEQ_GUESS_BEFORE ? 0.350 : 0.0;
    double after  = guess == UEQ_GUESS_AFTER  ? 0.350 : 0.0;
    const UeqStep UEQ_STEPS[] = {
      {NULL,                    &TPTP_UEQ_V25_00,           0.020, UEQ_SINE},
      {NULL,                    &TPTP_UEQ_V25_33,           0.020, UEQ_SINE},
      {NULL,                    &TPTP_UEQ_V25_18,           0.020, UEQ_SINE},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_SLSQ], 0.012, UEQ_LARGE_PROBE},
      {NULL,                    &TPTP_UEQ_V25_09,           0.012, UEQ_MAIN},
      {&TPTP_UEQ_ENCOMPASS,     NULL,                       0.006, UEQ_PROBE},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_PLSQ], 0.006, UEQ_PROBE},
      {NULL,                    &TPTP_UEQ_V25_12,           0.005, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_31,           0.007, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_21,           0.010, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_39],   0.018, UEQ_PROBE},
      {NULL,                    &TPTP_UEQ_V25_20,           0.006, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_07,           0.010, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_CMIN], 0.008, UEQ_PROBE},
      {NULL,                    &TPTP_UEQ_V25_19,           0.017, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_01,           0.018, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_24,           0.006, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_SLSQ], 0.012, UEQ_REGULAR_PROBE},
      {NULL,                    &TPTP_UEQ_V25_35,           0.006, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_23,           0.008, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_36,           0.010, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_45,           0.020, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_V25_16,           0.020, UEQ_MAIN},
      {NULL,                    NULL,                       0.040, UEQ_FMB},
      {NULL,                    &TPTP_UEQ_V25_30,           lpo,   UEQ_MAIN},
      {NULL,                    &guarded,                   0.075, UEQ_GUARD},
      {NULL,                    &TPTP_UEQ_V25_40,           0.016, UEQ_SINGLE},
      {NULL,                    &TPTP_UEQ_V25_41,           0.040, UEQ_ABSORB},
      {NULL,                    &TPTP_UEQ_V25_34,           0.040, UEQ_CONDITIONAL},
      {NULL,                    &TPTP_UEQ_V25_42,           0.040, UEQ_SPLIT},
      {NULL,                    &TPTP_UEQ_V25_43,           0.040, UEQ_SMALL},
      {&TPTP_UEQ_EQUALS,        NULL,                       0.004, UEQ_MAIN},
      {&TPTP_UEQ_NARROWQ,       NULL,                       0.015, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_39],   before, UEQ_PROBE},
      {NULL,                    &TPTP_UEQ_V25_28,           0.350, UEQ_MAIN},
      {NULL,                    &TPTP_UEQ_FOLLOW[UEQ_39],   after, UEQ_PROBE},
      {&TPTP_UEQ_ENCOMPASS,     NULL,                       0.145, UEQ_MAIN},
      {&TPTP_UEQ_OTTER_LPO,     NULL,                       0.003, UEQ_MAIN},
      {&TPTP_UEQ_UNFOLD_TGT_BD, NULL,                       0.002, UEQ_MAIN},
      {&TPTP_UEQ_LPO_CAP,       NULL,                       0.004, UEQ_MAIN},
      {&TPTP_UEQ_WM,            NULL,                       0.003, UEQ_MAIN},
      {&TPTP_UEQ_LPO_GROUND,    NULL,                       0.002, UEQ_MAIN},
      {&TPTP_UEQ_LPO_GOAL,      NULL,                       0.011, UEQ_MAIN},
      {&TPTP_UEQ_TWEE_RAW,      NULL,                       0.150, UEQ_MAIN},
    };
    size_t n_ueq = sizeof UEQ_STEPS / sizeof UEQ_STEPS[0];
    // Start the same uniform climb that the later model slot continues.
    // Avoid a separate process or a repeated probe in named lane runs.
    if (g_tptp_ueq_lane == NULL && count <= 600 && (g_tptp_slices == NULL || launch)) {
      double end = cli_wall_now() + fmin(0.020, 0.001 * wall);
      if (tptp_run_fmb_slice_ex(clauses, count, pre, 0, end, deadline, heap_base,
                                1, (FmbOptions){.start_n = 1u, .probe = 1u})) {
        fmb_lat_release(&lat);
        strcpy(g_tptp_winner, "fmb-small");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    // A worker inherits the prepared input and any paused model search.
    // The parent owns the returned answer and frees its copy of the input.
    int parallel = 0;
    if (g_tptp_slices != NULL) {
      for (size_t i = 0; i < sizeof TPTP_UEQ_CHAMPIONS / sizeof TPTP_UEQ_CHAMPIONS[0]; i++) {
        tptp_slice_add(TPTP_UEQ_CHAMPIONS[i].name, 0.0, &TPTP_UEQ_CHAMPIONS[i], NULL);
      }
      if (lattice && !launch) {
        tptp_slice_add("lattice", lat_cap, NULL, NULL);
      }
      for (size_t i = 0; i < n_ueq; i++) {
        const UeqStep *step = &UEQ_STEPS[i];
        if (!enabled[step->kind] || step->frac == 0.0) {
          continue;
        }
        double sec = step->frac * wall;
        if (launch && step->kind == UEQ_FMB && count <= 600) {
          // A different worker could claim a later resume. Give the
          // model builder both parts of its budget together.
          sec = fmin(sec, 3.0) + fmin(14.0, 0.04 * wall);
        }
        tptp_slice_add(step->kind == UEQ_FMB ? "fmb" : step->cfg != NULL ? step->cfg->name : step->lane->name,
                       sec, step->cfg, step->lane);
      }
      double total = 0.0;
      for (size_t i = 0; i < n_follow; i++) {
        total += TPTP_UEQ_FOLLOW[i].share > 0.0 ? TPTP_UEQ_FOLLOW[i].share : 1.0;
      }
      for (size_t i = 0; i < n_follow; i++) {
        double sh = TPTP_UEQ_FOLLOW[i].share > 0.0 ? TPTP_UEQ_FOLLOW[i].share : 1.0;
        tptp_slice_add(TPTP_UEQ_FOLLOW[i].name, TPTP_UEQ_FOLLOW_FRAC * wall * sh / total,
                       &TPTP_UEQ_FOLLOW[i], NULL);
      }
      int role = launch ? g_tptp_dispatch.start(g_tptp_dispatch.arg) : 0;
      if (role == 0) {
        fmb_lat_release(&lat);
        embedded_free(pre);
        return "Slices";
      }
      parallel = role > 0;
    }
    VppSineCache premises = {0};
    int late = 0;
    for (size_t i = 0; parallel || i < n_ueq; i++) {
      double now = cli_wall_now();
      if (now >= deadline || embedded_abort_requested()) {
        break;
      }
      u32 shuffle = 0u;
      UeqStep picked;
      const UeqStep *step;
      double cap;
      if (parallel) {
        const TptpSlice *slice = g_tptp_dispatch.take(g_tptp_dispatch.arg, &cap);
        if (slice == NULL) {
          break;
        }
        picked = (UeqStep){slice->lane, slice->cfg, 0.0, slice->lane || slice->cfg ? UEQ_MAIN : UEQ_FMB};
        shuffle = slice->shuffle;
        step = &picked;
      } else {
        step = &UEQ_STEPS[i];
        if (step->frac == 0.0 || (!enabled[step->kind] && g_tptp_ueq_lane == NULL)) {
          continue;
        }
        cap = g_tptp_ueq_lane != NULL ? wall : step->frac * wall;
      }
      const char *step_name = step->kind == UEQ_FMB ? "fmb"
                              : step->cfg != NULL ? step->cfg->name
                                                  : step->lane->name;
      // --ueq-lane runs one step alone, or one configuration of TPTP_UEQ_FOLLOW
      // or TPTP_UEQ_CLAUSAL below.
      if (g_tptp_ueq_lane != NULL &&
          (step->kind == UEQ_PROBE || step->kind == UEQ_LARGE_PROBE ||
           step->kind == UEQ_REGULAR_PROBE || strcmp(g_tptp_ueq_lane, step_name) != 0)) {
        continue;
      }
      if (step->kind == UEQ_FMB) {
        g_tptp_load.model_attempted = 1u;
        if (!parallel || count > 600) {
          cap = fmin(cap, 3.0);
        }
        // Keep the original end of this slot. A paused order search
        // spends only the time already set aside for model building.
        if (lat.sat != NULL) {
          int got = fmb_lattice(clauses, count, pre, lat_op, &lat, fmin(deadline, now + cap));
          fmb_lat_release(&lat);
          HEAP_NEXT = heap_base;
          if (g_tptp_trace) {
            fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "lattice-resume",
                    now - g_tptp_t0, cli_wall_now() - g_tptp_t0, got);
          }
          if (got) {
            vpp_sine_cache_free(&premises);
            strcpy(g_tptp_winner, "lattice-resume");
            embedded_free(pre);
            return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
          }
        }
        int ok = g_fmb.resumable && g_fmb.probe
                   ? tptp_resume_fmb_slice_ex(pre, 0, now + cap, deadline, heap_base, TPTP_FMB_MAIN)
                   : tptp_run_fmb_slice_ex(clauses, count, pre, 0, now + cap, deadline, heap_base,
                                            1, (FmbOptions){.start_n = 1u});
        if (ok) {
          vpp_sine_cache_free(&premises);
          strcpy(g_tptp_winner, "fmb");
          embedded_free(pre);
          return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
        }
        continue;
      }
      // Leave the finite-model builder its second turn when every
      // earlier search used its entire allowance.
      late |= step->cfg == &TPTP_UEQ_V25_28;
      if (!parallel && late && g_tptp_ueq_lane == NULL &&
          (g_fmb.resumable || g_fmb_wall_stopped) && count <= 600) {
        cap = fmin(cap, deadline - now - fmin(14.0, 0.04 * wall));
        if (cap <= 0.0) {
          break;
        }
      }
      double slice_end = fmin(deadline, now + cap);
      const char *st;
      if (step->cfg != NULL) {
        FofPpCfg cfg = *step->cfg;
        cfg.shuffle = shuffle;
        // A unit input cannot reload. Later selections use the same
        // clause list even after another strategy tried all the units.
        if (large_sine || (step->kind == UEQ_SINE && g_tptp_load.unit_input)) {
          cfg.sine_cache = &premises;
        }
        int got = tptp_run_cfg(clauses, goals, count, &cfg, slice_end, deadline, options, heap_base);
        st = got != 0 ? tptp_status_from_r(got) : "GaveUp";
      } else {
        TptpUeqLane lane = *step->lane;
        lane.shuffle = shuffle;
        st = tptp_ueq_run_lane(1, clauses, goals, count, slice_end, &lane);
      }
      if (getenv("THVM_ATP_VERBOSE") != NULL) {
        fprintf(stderr, "TPTP: ueq lane %s %s %.2fs\n", step_name, st, cli_wall_now() - now);
      }
      if (tptp_status_decided(st)) {
        vpp_sine_cache_free(&premises);
        fmb_lat_release(&lat);
        snprintf(g_tptp_winner, sizeof g_tptp_winner, "%s", step_name);
        embedded_free(pre);
        return st;
      }
    }
    vpp_sine_cache_free(&premises);
    fmb_lat_release(&lat);
    if (parallel) {
      embedded_free(pre);
      return "Timeout";
    }
    if (g_tptp_ueq_lane != NULL) {
      g_fmb.resumable = 0;
      g_fmb_wall_stopped = 0;
    }
    if ((g_fmb.resumable || g_fmb_wall_stopped) && count <= 600 && cli_wall_now() < deadline && !embedded_abort_requested()) {
      // wall is what the load left of --wall: under 15 s at a 15 s wall.
      double fmb_more = fmin(14.0, 0.04 * wall);
      int ok = g_fmb.resumable
                 ? tptp_resume_fmb_slice(pre, 0, cli_wall_now() + fmb_more, deadline, heap_base)
                 : tptp_run_fmb_slice(clauses, count, pre, 0, cli_wall_now() + fmb_more, deadline, heap_base);
      if (ok) {
        strcpy(g_tptp_winner, "fmb-resume");
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    embedded_free(pre);
    if (g_tptp_ueq_lane != NULL) {
      const FofPpCfg *lane = NULL;
      if (strcmp(g_tptp_ueq_lane, TPTP_UEQ_AVATAR.name) == 0) {
        lane = &TPTP_UEQ_AVATAR;
      } else {
        for (size_t i = 0; i < sizeof TPTP_UEQ_CLAUSAL / sizeof TPTP_UEQ_CLAUSAL[0]; i++) {
          if (strcmp(g_tptp_ueq_lane, TPTP_UEQ_CLAUSAL[i].name) == 0) {
            lane = &TPTP_UEQ_CLAUSAL[i];
            break;
          }
        }
        for (size_t i = 0; i < sizeof TPTP_UEQ_FOLLOW / sizeof TPTP_UEQ_FOLLOW[0]; i++) {
          if (strcmp(g_tptp_ueq_lane, TPTP_UEQ_FOLLOW[i].name) == 0) {
            lane = &TPTP_UEQ_FOLLOW[i];
            break;
          }
        }
        for (size_t i = 0; i < sizeof TPTP_UEQ_CHAMPIONS / sizeof TPTP_UEQ_CHAMPIONS[0]; i++) {
          if (strcmp(g_tptp_ueq_lane, TPTP_UEQ_CHAMPIONS[i].name) == 0) {
            lane = &TPTP_UEQ_CHAMPIONS[i];
            break;
          }
        }
      }
      if (lane != NULL) {
        r = tptp_run_cfg(clauses, goals, count, lane, deadline, deadline, options, heap_base);
      }
      return r != 0 ? tptp_status_from_r(r) : cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_UEQ_FOLLOW, n_follow,
                          TPTP_UEQ_FOLLOW_FRAC * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_UEQ_CLAUSAL,
                          sizeof TPTP_UEQ_CLAUSAL / sizeof TPTP_UEQ_CLAUSAL[0],
                          0.90 * (deadline - cli_wall_now()), deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    if (count > 20) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                            sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                            0.5 * (deadline - cli_wall_now()), deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          deadline - cli_wall_now(), deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // --- 2. Plain TF0 portfolio (tag erasure + FMB, then native sort-indexed equality) ---
  // Guard predicates keep a function-free typed problem function-free, so its
  // instances are propositional (tools/atp_cli/epr.c). Only a refutation
  // counts: the instances know no arithmetic.
  if ((is_tf0 || is_tfa) && use_portfolio && g_tptp_raw_pre != NULL &&
      tptp_typed_is_epr(clauses, count)) {
    int axioms = (int)options.tfa_axioms, guards = g_tff_sort_guards;
    const char *early = NULL;
    FofRelevance no_rel = {0};
    embedded_free(pre);
    pre = NULL;
    // A domain closure over the 200 states of a bound stays one clause.
    int loaded = tptp_load_problem(g_tptp_raw_pre, 0, 1, is_tfa ? 2 : axioms, 1, 0, -1, -1,
                                   (TptpInputPasses){.whole = 1u}, no_rel, deadline,
                                   &pre, &clauses, &goals, &count, &early);
    if (loaded) {
      heap_base = HEAP_NEXT;
      r = epr_slice(clauses, count, pre, EPR_GROUND, cli_wall_now() + 0.25 * wall, deadline, heap_base);
      if (r == 0) {
        r = epr_slice(clauses, count, pre, EPR_INSTGEN, cli_wall_now() + 0.05 * wall, deadline, heap_base);
      }
      embedded_free(pre);
      if (r == 1) {
        return tptp_status_from_r(r);
      }
      r = 0;
    }
    pre = NULL;
    if (!tptp_load_phase(g_tptp_raw_pre, 0, 1, axioms, guards, 0, no_rel, deadline,
                         &pre, &clauses, &goals, &count, &early)) {
      return tptp_status_decided(early) ? early : "GaveUp";
    }
    heap_base = HEAP_NEXT;
  }

  if (is_tf0 && use_portfolio) {
    // Proof lanes cannot answer a satisfiable input unless they saturate,
    // and half of the typed models take under 0.06 s. Without a conjecture
    // most inputs have a model, so a second slot follows a short refutation.
    double model_slot[] = {fmin(0.06, 0.004 * wall), fmin(0.4, 0.027 * wall)};
    u32 n_slots = g_cli_fof_conjecture ? 1u : 2u;
    for (u32 j = 0u; j < n_slots; j++) {
      if (tptp_tf0_models(clauses, count, pre, j == 0u ? TF0_MODELS_FIRST : TF0_MODELS_NEXT,
                          cli_wall_now() + model_slot[j], deadline, heap_base)) {
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
      if (j + 1u < n_slots) {
        r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                         cli_wall_now() + fmin(0.12, 0.008 * wall), deadline, options, heap_base);
        if (r != 0) {
          embedded_free(pre);
          return tptp_status_from_r(r);
        }
      }
    }
    r = tptp_run_cfg(clauses, goals, count, &FOF_SUP_PREDICATES,
                     cli_wall_now() + fmin(1.0, 0.06 * wall), deadline, options, heap_base);
    if (r != 0) {
      embedded_free(pre);
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                     cli_wall_now() + fmin(1.5, 0.06 * wall), deadline, options, heap_base);
    if (r != 0) {
      embedded_free(pre);
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          0.18 * wall, deadline, options, heap_base);
    if (r != 0) {
      embedded_free(pre);
      return tptp_status_from_r(r);
    }
    // Without a conjecture, 0.45 of a short wall (docs/ATP/finite_models.md).
    double tf0_fmb_cap = g_cli_fof_conjecture ? fmin(5.0, 0.15 * wall) : fmin(14.0, 0.45 * wall);
    if (tptp_tf0_models(clauses, count, pre, TF0_MODELS_LAST, cli_wall_now() + tf0_fmb_cap,
                        deadline, heap_base)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    embedded_free(pre);
    // Phase 2a: native sort-indexed equality + formula SInE (sup-native-sine)
    if (g_tptp_raw_pre != NULL && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance vs_rel = {.sine = &TPTP_SINE_VS};
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 0, 2, 0, vs_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_SINE,
                              sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0],
                              0.20 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    // Phase 2b: native sort-indexed equality (full clauses + SInE extra)
    if (g_tptp_raw_pre != NULL && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 0, 2, 0, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        if (huge_in) {
          r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_NATIVE_SOS,
                           cli_wall_now() + 0.10 * wall, deadline, options, heap_base);
          if (r != 0) {
            return tptp_status_from_r(r);
          }
        }
        r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_NATIVE_S2A,
                         cli_wall_now() + 0.08 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                              sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                              0.10 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                              sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // --- 3. TFA portfolio (CDCL(T) already ran; full axioms -> tha=off -> order-only+native) ---
  if (is_tfa && use_portfolio) {
    embedded_free(pre);
    FofPpCfg picks[4];
    size_t n_picks;
    r = tptp_run_slots(clauses, goals, count,
                       count > 2000 ? TPTP_SLOTS(TPTP_TFA_LARGE_SLOTS) : TPTP_SLOTS(TPTP_TFA_SLOTS),
                       wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          0.30 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_TFA_VCASC_LANES,
                          sizeof TPTP_TFA_VCASC_LANES / sizeof TPTP_TFA_VCASC_LANES[0],
                          0.06 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_UNFOLD,
                     cli_wall_now() + 0.03 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                     cli_wall_now() + 0.03 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    // The tfa workstream's slot: order-only axioms and native arithmetic,
    // early, for the proofs the ground arithmetic check (fol_arith_refute)
    // closes within a few thousand steps.
    static const FofPick FOF_SUP_TFA_TH[] = {
      {"vamp-pre", 0.3}, {"vamp-lpo", 0.25}, {"vamp-sos", 0.25}, {"vamp-lpo-sac", 0.2},
    };
    if (g_tptp_raw_pre != NULL && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
#ifdef THVM_TPTP_EMBEDDED
      tv_emb_memo_reset(decide_sec);
#endif
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 1, 2, 0, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        n_picks = fof_sup_picks(FOF_SUP_TFA_TH, sizeof FOF_SUP_TFA_TH / sizeof FOF_SUP_TFA_TH[0],
                                picks);
        r = tptp_run_cfg_list(clauses, goals, count, picks, n_picks,
                              0.10 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    if (g_tptp_raw_pre != NULL && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 2, 2, 0, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_TFA_NOAX,
                              sizeof FOF_SUP_TFA_NOAX / sizeof FOF_SUP_TFA_NOAX[0],
                              0.18 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_NOAX,
                         cli_wall_now() + 0.08 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        n_picks = fof_sup_picks(FOF_SUP_TFA_AX2, sizeof FOF_SUP_TFA_AX2 / sizeof FOF_SUP_TFA_AX2[0],
                                picks);
        r = tptp_run_cfg_list(clauses, goals, count, picks, n_picks,
                              0.10 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    if (g_tptp_raw_pre != NULL && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 1, 2, 0, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        n_picks = fof_sup_picks(FOF_SUP_TFA_NAT, sizeof FOF_SUP_TFA_NAT / sizeof FOF_SUP_TFA_NAT[0],
                                picks);
        r = tptp_run_cfg_list(clauses, goals, count, picks, n_picks,
                              0.10 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                              sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // --- 4. THF portfolio (plain TH0/TH1 encoding + SInE extra, then comprehension constants) ---
  if (is_thf && use_portfolio) {
    embedded_free(pre);
    // The first-order phases share what the higher-order slots leave.
    double hol_wall = wall;
    if (hol_auto) {
      wall -= hol_later_sec() * wall / 15.0;
    }
    // The classic order is for the comprehension phase itself, so the short
    // attempt in its encoding must not decide first.
    const char *classic_env = getenv("THVM_TPTP_THF_CLASSIC");
    u8 classic = classic_env != NULL && strcmp(classic_env, "1") == 0;
    // A proof found in the right encoding usually takes under 0.05 s, but
    // the later encodings start after seconds of search in the plain one.
    // Try a few lanes briefly in each encoding that applies, then go back.
    if (thf_auto && count < THF_OPEN_CLAUSES) {
      static const struct {
        int comp;
        const FofPpCfg *lane[3];
      } opening[] = {
        {0, {&FOF_SUP_VAMP[0], &FOF_SUP_VAMP[1], &FOF_SUP_SCHEDULE[0]}},
        {4, {&FOF_SUP_SCHEDULE[0], &FOF_SUP_SCHEDULE[1], &FOF_SUP_VAMP[0]}},
        {2, {&FOF_SUP_VAMP[0], &FOF_SUP_VAMP[1], NULL}},
        {1, {&FOF_SUP_VAMP[0], &FOF_SUP_VAMP[1], NULL}},
      };
      int open_ho = g_thf_has_ho_var && g_tptp_raw_pre != NULL;
      int open_abs = open_ho && g_thf_nabs > 0;
      int loaded = 0;
      double slot = fmin(0.05, 0.0034 * wall);
      FofRelevance no_rel = {0};
      for (size_t j = 0u; j < sizeof opening / sizeof opening[0]; j++) {
        int comp = opening[j].comp;
        const char *early = NULL;
        if ((comp != 0 && !open_ho) || (comp == 4 && !open_abs) || (comp == 1 && classic)) {
          continue;
        }
        if (comp != 0) {
          loaded = comp;
          if (!tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, comp, no_rel, deadline,
                               &pre, &clauses, &goals, &count, &early)) {
            if (tptp_status_decided(early)) {
              return early;
            }
            continue;
          }
          heap_base = HEAP_NEXT;
          embedded_free(pre);
          if ((comp == 2 && g_thf_npartial == 0) || count >= THF_OPEN_CLAUSES) {
            continue;
          }
        }
        const char *why = g_fof_claim_why;
        g_fof_claim_why = "only refutations preempt the higher-order phases";
        for (u32 k = 0u; k < 3u && opening[j].lane[k] != NULL; k++) {
          r = tptp_run_cfg(clauses, goals, count, opening[j].lane[k], cli_wall_now() + slot,
                           deadline, options, heap_base);
          if (r == 1) {
            g_fof_claim_why = why;
            return tptp_status_from_r(r);
          }
        }
        g_fof_claim_why = why;
      }
      if (loaded != 0) {
        const char *early = NULL;
        if (!tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 0, no_rel, deadline,
                             &pre, &clauses, &goals, &count, &early)) {
          return tptp_status_decided(early) ? early : "GaveUp";
        }
        heap_base = HEAP_NEXT;
        embedded_free(pre);
      }
    }
    if (hol_auto) {
      const char *status = hol_run_round(HOL_SECOND, g_tptp_raw_pre, hol_wall, deadline);
      if (status != NULL) {
        return status;
      }
    }
    if (count >= 4000) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                            sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                            0.34 * wall, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                            sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                            0.26 * wall, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    } else {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                            sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                            0.38 * wall, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
      if (count > 60) {
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                              sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                              0.14 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      }
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_URR,
                          sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0],
                          0.06 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                     cli_wall_now() + 0.06 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    if (hol_auto) {
      const char *status = hol_run_round(HOL_THIRD, g_tptp_raw_pre, hol_wall, deadline);
      if (status != NULL) {
        return status;
      }
    }
    // A variable of function type and abstractions of the conjecture's
    // formulas: the superposition lanes run on that encoding below instead.
    int ho = g_thf_has_ho_var && g_tptp_raw_pre != NULL;
    int abs_phase = ho && g_thf_nabs > 0;
    if (!abs_phase) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SCHEDULE,
                            sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0],
                            0.06 * wall, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                          sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                          (g_thf_has_ho_var ? 0.08 : 0.14) * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    if (cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *st = tptp_ueq_tail_lane(clauses, goals, count,
                                          fmin(deadline, cli_wall_now() + 0.04 * wall),
                                          &TPTP_UEQ_TGT_FOLD);
      if (tptp_status_decided(st)) {
        return st;
      }
    }
    // A variable of function type: the encoding with higher-order Skolem
    // functions and partial applications as terms (thf_encode.c th_hosk,
    // th_put_partials), then with the comprehension constants.
    FofRelevance no_rel = {0};
    // The abstractions of the conjecture's formulas (thf_encode.c
    // th_put_abstractions; the plain encoding counted them in g_thf_nabs)
    // under the plain superposition lanes, in the main phase's slot for
    // them, so the phases below start no later: each lane proves some of
    // the witnesses they supply in under 0.25 s (ANA129^1, SEV074^5,
    // SEV260^5, SEV384^5).  Without the comprehension constants, which
    // swamp the search for ANA129^1.
    if (abs_phase && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      if (tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 4, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SCHEDULE,
                              sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0],
                              0.06 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    if (ho && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      if (tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 2, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        if (g_thf_npartial > 0) {
          r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                                sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                                0.10 * wall, deadline, options, heap_base);
          if (r != 0) {
            return tptp_status_from_r(r);
          }
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    if (ho && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      if (tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 1, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        TptpSolveOptions phase_options = options;
        phase_options.classic_order = classic;
        if (phase_options.classic_order && g_tptp_trace) {
          fprintf(stderr, "tptp THF comprehension order: classic\n");
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                              sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                              0.20 * wall, deadline, phase_options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                         cli_wall_now() + 0.06 * wall, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    // What is left of the wall: the plain encoding (reloaded after the
    // higher-order phases) under the SInE superposition lanes, which the
    // lists above lack.
    if (cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      int loaded = !ho || tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 0, no_rel, deadline,
                                          &pre, &clauses, &goals, &count, &early);
      if (loaded) {
        if (ho) {
          heap_base = HEAP_NEXT;
          embedded_free(pre);
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_SINE,
                              sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    // Wall that every lane above leaves by saturating: the abstractions'
    // encoding again, under the superposition lanes with all of it (the
    // main phase's slot is short for a loaded machine: SEV074^5 gave up at
    // 10 s with it).
    if (abs_phase && cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      if (tptp_load_phase(g_tptp_raw_pre, 1, 0, 0, 0, 4, no_rel, deadline,
                          &pre, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SCHEDULE,
                              sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // --- 5. TF1 portfolio ---
  if (is_tf1 && use_portfolio) {
    embedded_free(pre);
    r = tptp_run_cfg(clauses, goals, count, &FOF_SUP_PREDICATES,
                     cli_wall_now() + fmin(1.0, 0.06 * wall), deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          0.34 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                          sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                          0.24 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &FOF_PREPASS,
                     cli_wall_now() + 0.10 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                          sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                          0.14 * wall, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SCHEDULE,
                          sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0],
                          deadline - cli_wall_now(), deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // --- 6. FOF / General CNF / explicit-flag default portfolio (CASC) ---
  int is_epr   = !is_tff && !is_thf && tptp_is_epr(clauses, count);
  int large_in = (rlen >= 65536u || (has_inc && count >= 40)) ? 1 : 0;
  int focus = use_portfolio && is_fof && !is_epr && !options.fsr && !options.sos &&
              options.order == NULL && count >= 12;
  TptpCnfInfo info = {0};
  int fmb_keep = 0;
  TptpSlots slots = is_epr                 ? (TptpSlots){0}
                    : focus && count < 512 ? TPTP_SLOTS(TPTP_SMALL_SLOTS)
                    : focus                ? TPTP_SLOTS(TPTP_LARGE_SLOTS)
                    : !cnf                 ? (TptpSlots){0}
                    : count <= 64          ? TPTP_SLOTS(TPTP_CNF_SMALL_SLOTS)
                    : count <= 512         ? TPTP_SLOTS(TPTP_CNF_SLOTS)
                                           : TPTP_SLOTS(TPTP_CNF_LARGE_SLOTS);
  int fitted = cnf || (focus && count < 512);
  int phases = slots.n == 0;
  if (!is_tff && !is_thf && options.fsr == 0 && options.sos == 0 && options.order == NULL) {
    if (fof_one_elt_sat(clauses, count) == 1 && fof_one_elt_claim_embedded(pre)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    // The model search below takes up to 0.9 s of 15 on formulas this large,
    // and most of their proofs need less than 0.1 s.
    if (count > 2000 && focus) {
      r = tptp_run_slots(clauses, goals, count, slots, wall, deadline, options, heap_base);
      if (r != 0) {
        embedded_free(pre);
        return tptp_status_from_r(r);
      }
      slots.n = 0;
    }
    fmb_keep = (count <= 2000) ? 1 : 0;
    r = tptp_first_order_open(clauses, goals, count, pre, is_epr, focus, cnf && !is_epr,
                              wall, deadline, options, heap_base);
    if (r == 0 && phases && is_fof && !is_epr) {
      r = tptp_run_slots(clauses, goals, count, TPTP_SLOTS(TPTP_NET_SLOTS), wall, deadline, options, heap_base);
    }
    if (r != 0) {
      embedded_free(pre);
      return tptp_status_from_r(r);
    }
    if (cnf) {
      if (!is_epr && count <= 2000) {
        info = tptp_cnf_info(clauses, count);
      }
      r = tptp_cnf_focus(clauses, goals, count, is_epr, info, wall, deadline, options, heap_base);
      if (r != 0) {
        embedded_free(pre);
        return tptp_status_from_r(r);
      }
    }
    if (cnf && !is_epr && !g_fmb_deep && pre != NULL) {
      u32 start = tptp_cnf_restart(info, count, &g_fmb);
      u32 trials = (start >= 4u) ? 2u : (start != 0u);
      for (u32 j = 0u; j < trials; j++) {
        double end = cli_wall_now() + fmin(2.5, 0.083 * wall);
        if (tptp_run_fmb_slice_ex(clauses, count, pre, 0, end, deadline, heap_base,
                                  1, (FmbOptions){.start_n = start + j})) {
          embedded_free(pre);
          return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
        }
        if (!g_fmb.resumable || g_fmb.resume_phase == FMB_RESUME_VERIFY ||
            g_fmb.resume_phase == FMB_RESUME_SORTS) {
          break;
        }
      }
    }
    // tools/atp_cli/epr.c: grounding to SAT where the grounding fits its
    // budget, else Inst-Gen in a shorter slot (superposition decides most
    // such problems, and some only it: on the MSC015 problems Inst-Gen
    // adds one instance per round).  At a 15 s wall the lane alone decides
    // 38 EPR gap problems by grounding, each within 4.8 s (up to 7 s under
    // load, hence 45%), and 122 guard problems, 119 of them within 2 s; it
    // refutes 13 gap problems by Inst-Gen, 10 of them within 1.3 s.
    if (is_epr) {
      double rem = deadline - cli_wall_now();
      r = epr_slice(clauses, count, pre, EPR_GROUND, cli_wall_now() + fmin(40.0, 0.45 * rem),
                    deadline, heap_base);
      if (r == 0) {
        double share = cnf && count >= 256 ? 0.15 : 0.10;
        r = epr_slice(clauses, count, pre, EPR_INSTGEN, cli_wall_now() + fmin(20.0, share * rem),
                      deadline, heap_base);
      }
      if (r != 0) {
        embedded_free(pre);
        return tptp_status_from_r(r);
      }
    }
    // A sort fixed at its constant count past the size the climb reached
    // (the KRS status constants): the multi-sorted search alone takes a
    // second slice at once.
    if (fmb_keep && fmb_ms_promising() &&
        tptp_resume_fmb_slice_ex(pre, 0, cli_wall_now() + fmin(6.0, 0.2 * wall), deadline, heap_base, TPTP_FMB_SORTS)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
  }
  if (!g_fmb.resumable && !(fmb_keep && g_fmb_wall_stopped)) {
    embedded_free(pre);
    pre = NULL;
  }

  if (is_epr) {
    double rem = deadline - cli_wall_now();
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_EPR,
                          sizeof FOF_SUP_EPR / sizeof FOF_SUP_EPR[0],
                          0.50 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          0.16 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    if (pre != NULL && (g_fmb.resumable || g_fmb_wall_stopped) && cli_wall_now() < deadline && !embedded_abort_requested()) {
      double fmb_end = cli_wall_now() + fmin(14.0, 0.18 * rem);
      int ok = g_fmb.resumable
                 ? tptp_resume_fmb_slice(pre, 0, fmb_end, deadline, heap_base)
                 : tptp_run_fmb_slice(clauses, count, pre, 0, fmb_end, deadline, heap_base);
      if (ok) {
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    if (is_fof && g_tptp_raw_pre != NULL && options.naming_threshold < 0 &&
        cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
      char *pre2 = NULL;
      if (tptp_load_phase_nm(g_tptp_raw_pre, 0, 0, 0, 0, 0, 2, no_rel, deadline,
                             &pre2, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        embedded_free(pre2);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_EPR,
                              sizeof FOF_SUP_EPR / sizeof FOF_SUP_EPR[0],
                              0.65 * (deadline - cli_wall_now()), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                              sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
      return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                          sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                          deadline - cli_wall_now(), deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
  }

  // Non-EPR FOF / CNF: the clausal phases, then resumable FMB, the UEQ lanes and a reload.
  {
    // The model search's last slot keeps its time: the table ends before it.
    int    parked   = pre != NULL && (g_fmb.resumable || g_fmb_wall_stopped) && !g_fmb_deep;
    double fmb_slot = is_fof && fitted && parked ? 0.12 * wall : 0.0;
    r = tptp_run_slots(clauses, goals, count, slots, wall, deadline - fmb_slot, options, heap_base);
    if (r == 0 && phases) {
      r = tptp_herbrand(clauses, goals, count, cli_wall_now() + 0.01 * wall, deadline, heap_base);
    }
    if (r == 0 && !fitted) {
      r = tptp_clausal_phases(clauses, goals, count, is_fof, focus, large_in, huge_in, has_inc,
                              info, wall, deadline, options, heap_base);
    }
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    // Not for a climb that refuted its sizes deep past its constants (fmb_deep).
    if (pre != NULL && (g_fmb.resumable || g_fmb_wall_stopped) && !g_fmb_deep && cli_wall_now() < deadline &&
        !embedded_abort_requested()) {
      double fmb_cap = !g_cli_fof_conjecture ? 24.0 : 18.0;
      double fmb_frac = cnf && count <= 32 && info.eq ? 0.11 : 0.20;
      double fmb_rem_frac = !g_cli_fof_conjecture ? 0.75 : 0.55;
      double fmb_more = fmin(fmb_cap, fmin(fmb_frac * wall,
                                           fmax(fmb_slot, fmb_rem_frac * (deadline - cli_wall_now()))));
      double fmb_end = cli_wall_now() + fmb_more;
      int ok = g_fmb.resumable
                 ? tptp_resume_fmb_slice(pre, 0, fmb_end, deadline, heap_base)
                 : tptp_run_fmb_slice(clauses, count, pre, 0, fmb_end, deadline, heap_base);
      if (ok) {
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    // Reload for NewCNF only after the last model search has
    // consumed its saved grounding.
    if (focus && g_tptp_load.on && options.naming_threshold < 0 && wall >= 2.0) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_FOF_FOCUS[FOCUS_NEW],
                       cli_wall_now() + fmin(1.0, 0.055 * wall), deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (cli_wall_now() < deadline && !embedded_abort_requested()) {
      double ueq_rem = deadline - cli_wall_now();
      double ueq_budget = (is_fof && wall >= 12.0 && g_tptp_raw_pre != NULL && options.naming_threshold < 0)
                            ? 0.35 * ueq_rem : ueq_rem;
      const char *st = tptp_ueq_tail_lane(clauses, goals, count,
                                          fmin(deadline, cli_wall_now() + 0.5 * ueq_budget),
                                          &TPTP_UEQ_TGT_FOLD);
      if (tptp_status_decided(st)) {
        return st;
      }
      st = tptp_ueq_tail_lane(clauses, goals, count,
                              fmin(deadline, cli_wall_now() + 0.5 * ueq_budget),
                              &TPTP_UEQ_WM);
      if (tptp_status_decided(st)) {
        return st;
      }
    }
    if (is_fof && wall >= 12.0 && g_tptp_raw_pre != NULL && options.naming_threshold < 0 &&
        cli_wall_now() < deadline && !embedded_abort_requested()) {
      const char *early = NULL;
      FofRelevance no_rel = {0};
      char *pre2 = NULL;
      if (tptp_load_phase_nm(g_tptp_raw_pre, 0, 0, 0, 0, 0, 2, no_rel, deadline,
                             &pre2, &clauses, &goals, &count, &early)) {
        heap_base = HEAP_NEXT;
        double rem2 = deadline - cli_wall_now();
        if (tptp_run_fmb_slice(clauses, count, pre2, 0,
                               cli_wall_now() + fmin(12.0, 0.55 * rem2), deadline, heap_base)) {
          embedded_free(pre2);
          return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
        }
        embedded_free(pre2);
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                              sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                              deadline - cli_wall_now(), deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      } else if (tptp_status_decided(early)) {
        return early;
      }
      return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
    }
    if (cli_wall_now() < deadline && !embedded_abort_requested()) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                            sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                            deadline - cli_wall_now(), deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
  }
  return embedded_abort_requested() || cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
}

static char *tptp_solve_text(const char *path, const char *text, double seconds,
                             TptpSolveOptions options, size_t *len) {
  static TContext prover_ctx;
  char *output = NULL;
  size_t output_size = 0;
  const u64 cells = 1ull << 26;
  const size_t bytes = (size_t)cells * sizeof(Term);
  Term *heap = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  TContext *saved_ctx = CURRENT_CTX;
  WnfThreadState *saved_wnf = CURRENT_WNF_STATE;
  jmp_buf *saved_recovery = thvm_heap_exhaust_jmp;
  int saved_exhausted = thvm_heap_exhausted;
  const char *saved_phase = g_thvm_phase;
  FolLoss saved_lost = g_fol_loss;
  int (*saved_abort)(void) = thvm_atp_abort_hook;
  double deadline = cli_wall_now() + seconds;
  const char *status = "ResourceOut";
  if (heap != MAP_FAILED) {
    prover_ctx.heap = heap;
    prover_ctx.heap_next = 1;
    thvm_set_current_ctx(&prover_ctx);
    g_embedded_heap_cells = cells;
    // Standalone parsing can leave libc allocations in the shared
    // front end. Release them before free starts expecting a header.
    tptp_reset();
    g_embedded_active = 1;
    g_embedded_cnf_abort = embedded_abort_requested;
    g_tptp_raw_pre = NULL;
    g_fol_wide_cut = g_fol_lit_limit = FOL_WIDE_LITS;
    g_cli_probpath = path;
    g_cli_want_proof = g_prov_on = g_tp_ren_on = 1;
    g_cli_fe_deadline = deadline;
    g_fol_loss = (FolLoss){0};
    g_thvm_phase = "TPTP";
    jmp_buf recovery;
    g_tp_giveup_trap = thvm_heap_exhaust_jmp = &recovery;
    thvm_heap_exhausted = 0;
    g_tp_giveup_trap_why[0] = '\0';
    if (setjmp(recovery) == 0) {
      status = seconds > 0.0 ? tptp_solve(text, deadline, options) : "Timeout";
    } else {
      status = cli_fe_late() ? "Timeout" :
               (thvm_heap_exhausted || g_tptp_completion.exhausted || g_embedded_oom ||
                strstr(g_tp_giveup_trap_why, "out of memory") != NULL ||
                strstr(g_tp_giveup_trap_why, "exceeds symbol bound") != NULL) ? "ResourceOut" : "Error";
      g_cli_prepass_proof = NULL;
      if (getenv("THVM_ATP_VERBOSE") != NULL && g_tp_giveup_trap_why[0] != '\0') {
        fprintf(stderr, "TPTP: %s\n", g_tp_giveup_trap_why);
      }
    }
    char *found = g_cli_prepass_proof;
    if (found != NULL && (setjmp(recovery) != 0 || !hol_reprove(status, deadline))) {
      g_cli_prepass_proof = found;
    }
    tptp_completion_reset();
    hol_problem_free();
    thvm_atp_abort_hook = saved_abort;

    const char *proof = g_cli_prepass_proof != NULL ? g_cli_prepass_proof : "";
    FILE *stream = open_memstream(&output, &output_size);
    if (stream != NULL) {
      fprintf(stream, "%s\n", status);
      tp_unrename_write(stream, proof, strlen(proof));
      fclose(stream);
    }
    tptp_sys_free(g_tptp_raw_pre);
    tptp_sys_free(g_tptp_raw_in_main);
    g_tptp_raw_pre = NULL;
    g_tptp_raw_in_main = NULL;
    g_tptp_raw_nrec = 0u;
    g_tptp_raw_has_inc = 0;
    tptp_reset();
    embedded_alloc_reset();
    lemma_share_drop();
    g_tp_giveup_trap = NULL;
    g_embedded_heap_cells = 0;
    prover_ctx.heap = NULL;
    thvm_set_current_ctx(saved_ctx);
    CURRENT_WNF_STATE = saved_wnf;
    munmap(heap, bytes);
  }
  thvm_heap_exhaust_jmp = saved_recovery;
  thvm_heap_exhausted = saved_exhausted;
  g_thvm_phase = saved_phase;
  g_fol_loss = saved_lost;
  *len = output_size;
  return output;
}
