#include <ctype.h>
#include <fcntl.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>

static WolframLibraryData g_tptp_lib;
static atomic_flag g_tptp_busy = ATOMIC_FLAG_INIT;
static int g_tptp_aborted;
static u32 g_tptp_abort_tick;
static char *g_tptp_raw_pre = NULL;
// tptp_inproc --ueq-lane=NAME: run that one step of the pure UEQ portfolio (a completion
// lane, fmb, or a clausal config) alone with the whole wall, to time lanes one by one.
static const char *g_tptp_ueq_lane = NULL;

static int embedded_abort_requested(void) {
  if (!g_tptp_aborted && (g_tptp_abort_tick++ & 0x3fu) == 0u &&
      g_tptp_lib != NULL && g_tptp_lib->AbortQ != NULL && g_tptp_lib->AbortQ()) {
    g_tptp_aborted = 1;
  }
  return g_tptp_aborted;
}

static void embedded_free_stream_buffer(char *buf) {
  free(buf);
}

static char *embedded_copy_proof(char *buf) {
  char *proof = embedded_strdup(buf);
  free(buf);
  return proof;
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

#include "../../../tools/atp_cli/embedded_alloc_on.h"
#include "../../../tools/atp_cli/tptp_include.c"
#include "../../../tools/atp_cli/tptp_ueq.c"
#include "../../../tools/atp_cli/equals_encode.c"
#include "../../../tools/atp_cli/def_unfold.c"
#include "../../../tools/atp_cli/curry.c"
#include "../../../tools/atp_cli/canon_input.c"
#include "../../../tools/atp_cli/fof_read.c"
#include "../../../tools/atp_cli/fof_prepass.c"
#include "../../../tools/atp_cli/provenance.c"
#include "../../../tools/atp_cli/vampire_pp.c"
#include "../../../tools/atp_cli/fof_split.c"
#include "../../../tools/atp_cli/proof_rewrite.c"
#include "../../../tools/atp_cli/completion_proof.c"
#include "../../../tools/atp_cli/embedded_completion.c"
#include "../../../tools/atp_cli/ifeq10.c"
#include "../../../tools/atp_cli/tff_arith.c"
#include "../../../tools/atp_cli/tff_erase.c"
#include "../../../tools/atp_cli/tff_fool.c"
#include "../../../tools/atp_cli/tff_tf1.c"
#include "../../../tools/atp_cli/tff_poly.c"
#include "../../../tools/atp_cli/tff_valid.c"
#include "../../../tools/atp_cli/tff_cert.c"
#include "../../../tools/atp_cli/thf_read.c"
#include "../../../tools/atp_cli/thf_encode.c"
#include "../../../tools/atp_cli/fmb.c"
#include "../../../tools/atp_cli/epr.c"
#include "../../../tools/atp_cli/embedded_alloc_off.h"

static void tptp_reset(void) {
  fof_sine_cache_invalidate();
  fmb_free_all();
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
  i10_reset();
  fol_arith_reset();
  g_fof_arith_attach = NULL;
  g_i10_tff = 0;
  g_i10_alloc_tick = 0;
  g_tfa_axiom_mode = 0;
  g_tff_sort_guards = 0;
  g_fof_nm_override = -1;
  g_thf_comprehension = 0;
  g_thf_partial = 0;
  g_thf_abstractions = 0;
  g_thf_has_ho_var = 0;
  tff_native_reset();
  g_tv_cert = NULL;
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

  g_prov_intro_rec = g_prov_intro_src = NULL;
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
  u8  urr;                // 0 off, 1 empty-clause URR, 2 full URR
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
  u8  thf_comp;           // 1 enable THF comprehension constants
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
static double g_tptp_t0    = 0.0;

// The clausal lanes that run Vampire's passive container and generation
// order (FofPpCfg.vorder, fof_lane_vampire_order): each answers more of the
// core lists' problems with them than without at 15 s, in paired reruns.
static const char *const TPTP_VORDER_LANES[] = {
  "epr-lpo", "sup-lpo-sos", "sup-sine-rev", "sup-sine-rev-sos", "sup-sine-tgt", "vamp-lpo",
  "vamp-lpo-av", "vamp-lpo-n10", "vamp-lpo-sac-vo", "vamp-lrg", "vamp-n10", "vamp-pre0", "vamp-rev",
  "vamp-s-n10", "vamp-s-n10w", "vamp-sos", "vamp-sos-sac", "vamp-sx-s10", "vamp-sx-sos",
  "vamp-sx-sossac", "vamp-sx-thf", "vamp-urr", "vamp-urr1", "vamp-urr2", "vamp-x-tgt",
  "vamp-x-urrs2a",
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

static int tptp_run_cfg(FolClause **clauses, const u8 *goals, int count,
                        const FofPpCfg *base, double lane_end, double deadline,
                        TptpSolveOptions options, u64 heap_base) {
  if (lane_end > deadline) {
    lane_end = deadline;
  }
  double now = cli_wall_now();
  if (lane_end <= now || embedded_abort_requested()) {
    return 0;
  }
  g_fof_pp_setup_sec = 0.0;
  g_fof_pp_steps     = 0u;
  FofPpCfg cfg = *base;
  cfg.share = 1.0;
  cfg.vorder = tptp_lane_vorder(cfg.name);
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
  u64 lost = g_fol_lost;
  jmp_buf lane_jb;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &lane_jb;
  thvm_heap_exhausted = 0;
  // One LPO comparison of large terms can outlast the lane (ueq-lpo-arity ran 25 s on a 1 s
  // wall on LAT080-1), and the saturation loop polls only between comparisons: the comparator
  // stops at the lane's end too.
  thvm_atp_arm_lpo_wall(lane_end - now);
  int result = 0;
  if (setjmp(lane_jb) == 0) {
    result = fof_clausal_prepass(clauses, goals, count, &cfg);
  } else {
    g_cli_prepass_proof = NULL;
    result = 0;
  }
  thvm_atp_arm_lpo_wall(0.0);
  thvm_heap_exhausted = 0;
  g_embedded_oom = 0;
  g_tp_giveup_trap = saved_giveup;
  thvm_heap_exhaust_jmp = saved_exhaust;
  g_cli_fe_deadline = saved_fe;
  fol_set_poll(NULL);
  cnf_set_wall_deadline(0.0);
  g_fol_lost = lost;
  HEAP_NEXT = heap_base;
  thvm_kbo_invalidate();
  thvm_lpo_invalidate();
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f setup %.3f steps %u r=%d\n", cfg.name,
            now - g_tptp_t0, cli_wall_now() - g_tptp_t0, g_fof_pp_setup_sec, g_fof_pp_steps, result);
  }
  if (result == 1 && g_cli_prepass_proof != NULL) {
    return 1;
  }
  if (result == 2) {
    return 2;
  }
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
                                 u64 heap_base, int keep_on_wall) {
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
  int claimed = fmb_run_ex(clauses, count, pre, keep_on_wall);
  g_cli_fe_deadline = saved_fe;
  HEAP_NEXT = heap_base;
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", "fmb", now - g_tptp_t0,
            cli_wall_now() - g_tptp_t0, claimed);
  }
  return claimed;
}

static int tptp_run_fmb_slice(FolClause **clauses, int count, const char *pre,
                              int is_typed, double slice_end, double deadline,
                              u64 heap_base) {
  return tptp_run_fmb_slice_ex(clauses, count, pre, is_typed, slice_end, deadline, heap_base, 0);
}

// ms_only: the multi-sorted search alone (fmb_resume_ms), the builder kept
// for a later slice.
static int tptp_resume_fmb_slice_ex(const char *pre, int is_typed, double slice_end,
                                    double deadline, u64 heap_base, int ms_only) {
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
  int claimed = ms_only ? fmb_resume_ms(pre) : fmb_resume(pre, 0);
  g_cli_fe_deadline = saved_fe;
  HEAP_NEXT = heap_base;
  if (g_tptp_trace) {
    fprintf(stderr, "tptp lane %-20s %7.3f..%7.3f r=%d\n", ms_only ? "fmb-ms" : "fmb-resume",
            now - g_tptp_t0, cli_wall_now() - g_tptp_t0, claimed);
  }
  return claimed;
}

static int tptp_resume_fmb_slice(const char *pre, int is_typed, double slice_end,
                                 double deadline, u64 heap_base) {
  return tptp_resume_fmb_slice_ex(pre, is_typed, slice_end, deadline, heap_base, 0);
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

// thf_comp: bit 0 adds the THF comprehension constants, bit 1 the
// higher-order Skolem functions and partial applications, bit 2 the
// abstractions of the conjecture's formulas (thf_encode.c).
static int tptp_load_phase_nm(const char *raw_pre, int is_thf, int is_tff,
                              int tfa_axioms, int tff_guards, int thf_comp,
                              int nm_override, FofRelevance relevance, double deadline,
                              char **pre_out, FolClause ***clauses_out,
                              u8 **goals_out, int *count_out, const char **early_out) {
  tptp_reset();
  embedded_alloc_reset();
  g_embedded_active = 1;
  HEAP_NEXT = 1;
  g_cli_probpath = "input";
  g_cli_want_proof = g_prov_on = g_tp_ren_on = 1;
  g_cli_fe_deadline = deadline;
  g_embedded_cnf_abort = embedded_abort_requested;
  g_tfa_axiom_mode = tfa_axioms;
  g_tff_sort_guards = tff_guards;
  g_thf_comprehension = thf_comp & 1;
  g_thf_partial = (thf_comp >> 1) & 1;
  g_thf_abstractions = (thf_comp >> 2) & 1;
  g_fof_nm_override = nm_override;
  *early_out = NULL;
  char *pre = embedded_strdup(raw_pre);
  if (pre == NULL) {
    *early_out = "ResourceOut";
    return 0;
  }
  if (is_thf) {
    g_tp_has_inc = 0;
    pre = thf_encode(pre);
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
  tp_fof_load(pre, clauses_out, goals_out, count_out);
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
  .kws = FOF_KWS_ARITY, .nwc10 = 20u, .fsr = 1, .age_depth = 1u,
  .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
  .formula_sine = &TPTP_SINE_REV, .share = 1.0,
};
static const FofPpCfg TPTP_CFG_SINE_REV_SOS = {
  .name = "sup-sine-rev-sos", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
  .discount = 1, .spb = FOF_SPB_UNITS, .sos = FOF_SOS_ACTIVE_AXIOMS, .rev_pol = 1u,
  .kws = FOF_KWS_ARITY, .nwc10 = 20u, .fsr = 1, .age_depth = 1u,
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
   .sac = 1, .sp = FOF_SP_ARITY, .der = 1, .age_depth = 1, .bd_mode = 2, .nwc10 = 200,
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
   .der = 1, .rev_pol = 1, .age_depth = 1, .bd_mode = 2, .nwc10 = 20, .unfold_defs = 1,
   .input_eq_resolution = 1, .vq = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .formula_sine = &TPTP_SINE_VC5, .share = 0.097},
  // lrs+1010_4_to=lpo:drc=off:sp=weighted_frequency:spb=goal_then_units:nwc=5:lftc=50:s2a=on:fgj=on:bd=all
  {.name = "vc-lrs+1010_4", .select = CNF_SELECT_VAMP_1010, .avatar = 1, .sup = 1, .discount = 0,
   .lrs = 1, .lpo = 1, .sp = FOF_SP_WEIGHTED_FREQUENCY, .spb = FOF_SPB_GOAL_THEN_UNITS, .s2a = 1,
   .der = 1, .age_depth = 1, .fgj = 1, .nwc10 = 50, .unfold_defs = 1, .drc = 1, .bs_off = 1,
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
   .kws = FOF_KWS_INV_PRECEDENCE, .der = 1, .age_depth = 1, .bd_mode = 2, .nwc10 = 12,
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
   .bd_mode = 2, .nwc10 = 50, .unfold_defs = 1, .tgt = 1, .input_eq_resolution = 1, .vq = 1,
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
   .nwc10 = 50, .unfold_defs = 1, .drc = 1, .bs_off = 1, .fsr = 1, .awr_age = 1, .awr_wt = 16,
   .goal_tier = -1, .sine = -1, .share = 0.75},
};

static const TptpUeqLane TPTP_UEQ_TWEE_RAW = {
  .name = "twee-raw", .steps = 500000u, .cp_weight_mode = 8u, .cp_set_ir_budget = 5u,
  .canon = 0u, .flatten_goal = 1u, .simpler_join = 1u, .lazy_ground_join = 1u,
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
// vpp.st a float; every other key an integer field.  Unnamed fields are zero, apart from
// sup=1, goal_tier=-1 and sine=-1.
typedef struct {
  const char *key;
  size_t      off;
  size_t      size;
} TptpCfgField;

#define TPTP_CFG_FIELD(f) {#f, offsetof(FofPpCfg, f), sizeof(((FofPpCfg *)0)->f)}
static const TptpCfgField TPTP_CFG_FIELDS[] = {
  TPTP_CFG_FIELD(select),   TPTP_CFG_FIELD(avatar),      TPTP_CFG_FIELD(sac),
  TPTP_CFG_FIELD(lrs),      TPTP_CFG_FIELD(sp),          TPTP_CFG_FIELD(spb),
  TPTP_CFG_FIELD(s2a),      TPTP_CFG_FIELD(slsq),        TPTP_CFG_FIELD(sup),
  TPTP_CFG_FIELD(discount), TPTP_CFG_FIELD(goal_tier),   TPTP_CFG_FIELD(sine),
  TPTP_CFG_FIELD(lpo),      TPTP_CFG_FIELD(fsr),         TPTP_CFG_FIELD(bsr),
  TPTP_CFG_FIELD(urr),      TPTP_CFG_FIELD(der),         TPTP_CFG_FIELD(cond),
  TPTP_CFG_FIELD(bce),      TPTP_CFG_FIELD(no_br),       TPTP_CFG_FIELD(rev_pol),
  TPTP_CFG_FIELD(kws),      TPTP_CFG_FIELD(age_depth),   TPTP_CFG_FIELD(fd_mode),
  TPTP_CFG_FIELD(bd_mode),  TPTP_CFG_FIELD(fgj),         TPTP_CFG_FIELD(nwc10),
  TPTP_CFG_FIELD(input_eq_resolution),                   TPTP_CFG_FIELD(sos),
  TPTP_CFG_FIELD(unfold_defs),                           TPTP_CFG_FIELD(tgt),
  TPTP_CFG_FIELD(vq),       TPTP_CFG_FIELD(lcm),         TPTP_CFG_FIELD(drc),
  TPTP_CFG_FIELD(doe),      TPTP_CFG_FIELD(bs_off),
  TPTP_CFG_FIELD(vpp.ss),   TPTP_CFG_FIELD(vpp.sd),
  TPTP_CFG_FIELD(vpp.sgt),  TPTP_CFG_FIELD(vpp.updr),    TPTP_CFG_FIELD(vpp.fde),
  TPTP_CFG_FIELD(vpp.ins),  TPTP_CFG_FIELD(vpp.erd),     TPTP_CFG_FIELD(vpp.tgt),
};
#undef TPTP_CFG_FIELD

static int tptp_cfg_set(FofPpCfg *c, AtpSineOptions *sine, const char *key, const char *val) {
  if (strcmp(key, "awr") == 0) {
    return sscanf(val, "%u:%u", &c->awr_age, &c->awr_wt) == 2;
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
  if (strcmp(key, "vpp.st") == 0) {
    c->vpp.st = (float)atof(val);
    return 1;
  }
  char *end;
  long v = strtol(val, &end, 10);
  if (end == val || *end != '\0') {
    return 0;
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

static int tptp_cfg_parse(const char *spec, FofPpCfg *c, AtpSineOptions *sine) {
  *c = (FofPpCfg){.name = "cfg", .sup = 1, .goal_tier = -1, .sine = -1, .share = 1.0};
  *sine = (AtpSineOptions){0};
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
  return 1;
}

// THVM_TPTP_LANE: an in-process clausal lane by name, run alone over the whole wall.
static const FofPpCfg *tptp_lane_by_name(const char *name) {
  static FofPpCfg       spec_cfg;
  static AtpSineOptions spec_sine;
  if (strncmp(name, "cfg:", 4) == 0) {
    return tptp_cfg_parse(name + 4, &spec_cfg, &spec_sine) ? &spec_cfg : NULL;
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
    {&TPTP_CFG_SINE_INC, 1u},
    {&TPTP_CFG_SINE_TGT, 1u},
    {&TPTP_CFG_UNFOLD, 1u},
    {&TPTP_CFG_LPO_SOS, 1u},
    {&TPTP_CFG_SINE_REV, 1u},
    {&TPTP_CFG_SINE_REV_SOS, 1u},
    {&TPTP_CFG_NATIVE_SOS, 1u},
    {&TPTP_CFG_NATIVE_S2A, 1u},
    {TPTP_VCASC_LANES, sizeof TPTP_VCASC_LANES / sizeof TPTP_VCASC_LANES[0]},
    {TPTP_VCASC2_LANES, sizeof TPTP_VCASC2_LANES / sizeof TPTP_VCASC2_LANES[0]},
    {TPTP_VORDER_DUAL_LANES, sizeof TPTP_VORDER_DUAL_LANES / sizeof TPTP_VORDER_DUAL_LANES[0]},
    {TPTP_TFA_VCASC_LANES, sizeof TPTP_TFA_VCASC_LANES / sizeof TPTP_TFA_VCASC_LANES[0]},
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

static const char *tptp_solve(const char *text, double deadline, TptpSolveOptions options) {
  g_tptp_t0    = cli_wall_now();
  g_tptp_trace = getenv("THVM_TPTP_TRACE") != NULL;
  char *raw_pre = tp_preprocess(g_cli_probpath, text);
  cli_fe_check("TPTP preprocessing");
  int has_inc  = g_tp_has_inc;
  size_t rlen  = strlen(raw_pre);
  int huge_in  = (rlen >= 262144u) ? 1 : 0;
  int is_thf   = thf_has_record(raw_pre);
  int is_tff   = !is_thf && tff_has_record(raw_pre);
  int is_tfa   = is_tff && (tp_raw_marker(raw_pre, "$int") ||
                            tp_raw_marker(raw_pre, "$rat") ||
                            tp_raw_marker(raw_pre, "$real"));
  int is_tf1   = is_tff && !is_tfa && tp_raw_marker(raw_pre, "!>");
  int is_tf0   = is_tff && !is_tfa && !is_tf1;
  int is_fof   = !is_thf && !is_tff && tp_raw_marker(raw_pre, "fof(");
  int is_ueq   = !is_thf && !is_tff && !tp_needs_clausal(raw_pre);

  FofRelevance relevance = options.relevance;
  int ranked = relevance.sine != NULL || relevance.mepo_limit > 0;
  int use_portfolio = options.strategy == TPTP_STRATEGY_DEFAULT && !ranked &&
                      options.completion == NULL && options.tfa_axioms == 0u &&
                      options.tff_guards == 0u;
  if (use_portfolio && (is_tf0 || is_tfa || is_thf || (is_fof && rlen < 524288u))) {
    g_tptp_raw_pre = tptp_sys_strdup(raw_pre);
  }

  char *pre = raw_pre;
  g_tfa_axiom_mode = (int)options.tfa_axioms;
  g_tff_sort_guards = (int)options.tff_guards;
  g_thf_comprehension = (int)options.thf_comp;
  g_thf_partial = 0;
  g_thf_abstractions = 0;
  g_fof_nm_override = options.naming_threshold;
  tv_emb_memo_reset(fmin(2.0, fmax(0.2, 0.16 * (deadline - cli_wall_now()))));
  if (is_thf) {
    g_tp_has_inc = 0;
    pre = thf_encode(pre);
    if (g_cli_thf_trivial_sat) {
      embedded_free(pre);
      return "Satisfiable";
    }
  } else if (is_tff) {
    g_tp_has_inc = 0;
    pre = tff_erase_relevance(pre, relevance);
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
  tp_fof_load(pre, &clauses, &goals, &count);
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
    return g_cli_prepass_proof != NULL ? proved : "GaveUp";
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
        cfg.nwc10 = options.nwc10;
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
    fprintf(stderr, "tptp load %.3f s, %d clause(s)\n", t0 - g_tptp_t0, count);
  }

  const char *only = getenv("THVM_TPTP_LANE");
  if (only != NULL && *only != '\0') {
    if (strcmp(only, "fmb") == 0) {
      int claimed = tptp_run_fmb_slice(clauses, count, pre, is_tf0, deadline, deadline, heap_base);
      embedded_free(pre);
      return claimed ? (g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable") : "Timeout";
    }
    embedded_free(pre);
    const FofPpCfg *lane = tptp_lane_by_name(only);
    if (lane == NULL) {
      return "Error";
    }
    r = tptp_run_cfg(clauses, goals, count, lane, deadline, deadline, options, heap_base);
    return r != 0 ? tptp_status_from_r(r) : "Timeout";
  }

  // --- 1. Pure UEQ portfolio (in-process CASC UEQ schedule + resumable FMB + sup fallback) ---
  if (is_ueq && options.fsr == 0 && options.sos == 0 && options.order == NULL) {
    if (fof_one_elt_sat(clauses, count) == 1 && fof_one_elt_claim_embedded(pre)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    static const FofPpCfg TPTP_UEQ_CLAUSAL[] = {
      {.name = "ueq-kbo-tgt", .select = CNF_SELECT_NONE, .avatar = 0, .sup = 1,
       .discount = 1, .tgt = 1, .fgj = 1, .bd_mode = 1,
       .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .share = 0.34},
      {.name = "ueq-lpo-tgt", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
       .discount = 1, .lpo = 1, .sp = FOF_SP_ARITY, .tgt = 1, .nwc10 = 12u, .bd_mode = 0,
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
    // A step runs a completion lane, a clausal configuration (cfg) or the finite-model finder.
    typedef struct {
      const TptpUeqLane *lane;
      const FofPpCfg    *cfg;
      double             frac;
      int                is_fmb;
    } UeqStep;
    static const UeqStep UEQ_STEPS[] = {
      {&TPTP_UEQ_TWEE_RAW,      NULL,                 0.170, 0},
      {NULL,                    NULL,                 0.04,  1},
      {&TPTP_UEQ_EQUALS,        NULL,                 0.007, 0},
      {&TPTP_UEQ_NARROWQ,       NULL,                 0.020, 0},
      {&TPTP_UEQ_OTTER_LPO,     NULL,                 0.013, 0},
      {&TPTP_UEQ_UNFOLD_TGT_BD, NULL,                 0.020, 0},
      {&TPTP_UEQ_LPO_CAP,       NULL,                 0.100, 0},
      {&TPTP_UEQ_ENCOMPASS,     NULL,                 0.120, 0},
      {&TPTP_UEQ_WM,            NULL,                 0.030, 0},
      {&TPTP_UEQ_KWS_PREC,      NULL,                 0.220, 0},
      {&TPTP_UEQ_LPO_GROUND,    NULL,                 0.007, 0},
      {&TPTP_UEQ_LPO_GOAL,      NULL,                 0.013, 0},
    };
    size_t n_ueq = sizeof UEQ_STEPS / sizeof UEQ_STEPS[0];
    for (size_t i = 0; i < n_ueq; i++) {
      double now = cli_wall_now();
      if (now >= deadline || embedded_abort_requested()) {
        break;
      }
      const UeqStep *step = &UEQ_STEPS[i];
      const char *step_name = step->is_fmb       ? "fmb"
                              : step->cfg != NULL ? step->cfg->name
                                                  : step->lane->name;
      // --ueq-lane runs a clausal configuration from TPTP_UEQ_CLAUSAL below instead.
      if (g_tptp_ueq_lane != NULL &&
          (step->cfg != NULL || strcmp(g_tptp_ueq_lane, step_name) != 0)) {
        continue;
      }
      double cap = g_tptp_ueq_lane != NULL ? wall : step->frac * wall;
      if (step->is_fmb) {
        cap = fmin(cap, 3.0);
        if (tptp_run_fmb_slice_ex(clauses, count, pre, 0, now + cap, deadline, heap_base, 1)) {
          embedded_free(pre);
          return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
        }
        continue;
      }
      double slice_end = fmin(deadline, now + cap);
      const char *st;
      if (step->cfg != NULL) {
        int got = tptp_run_cfg(clauses, goals, count, step->cfg, slice_end, deadline, options,
                               heap_base);
        st = got != 0 ? tptp_status_from_r(got) : "GaveUp";
      } else {
        st = tptp_ueq_run_lane(1, clauses, goals, count, slice_end, step->lane);
      }
      if (getenv("THVM_ATP_VERBOSE") != NULL) {
        fprintf(stderr, "TPTP: ueq lane %s %s %.2fs\n", step_name, st, cli_wall_now() - now);
      }
      if (tptp_status_decided(st)) {
        embedded_free(pre);
        return st;
      }
    }
    if (g_tptp_ueq_lane != NULL) {
      g_fmb.resumable = 0;
      g_fmb_wall_stopped = 0;
    }
    if ((g_fmb.resumable || g_fmb_wall_stopped) && count <= 600 && cli_wall_now() < deadline && !embedded_abort_requested()) {
      // wall is what the load left of --wall: under 15 s at a 15 s wall.
      double fmb_more = wall >= 12.0 ? fmin(14.0, 0.22 * wall) : fmin(1.5, 0.08 * wall);
      int ok = g_fmb.resumable
                 ? tptp_resume_fmb_slice(pre, 0, cli_wall_now() + fmb_more, deadline, heap_base)
                 : tptp_run_fmb_slice(clauses, count, pre, 0, cli_wall_now() + fmb_more, deadline, heap_base);
      if (ok) {
        embedded_free(pre);
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
      }
    }
    embedded_free(pre);
    if (g_tptp_ueq_lane != NULL) {
      for (size_t i = 0; i < sizeof TPTP_UEQ_CLAUSAL / sizeof TPTP_UEQ_CLAUSAL[0]; i++) {
        if (strcmp(g_tptp_ueq_lane, TPTP_UEQ_CLAUSAL[i].name) == 0) {
          r = tptp_run_cfg(clauses, goals, count, &TPTP_UEQ_CLAUSAL[i], deadline, deadline,
                           options, heap_base);
        }
      }
      return r != 0 ? tptp_status_from_r(r) : cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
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
  if (is_tf0 && use_portfolio) {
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
    if (tptp_run_fmb_slice(clauses, count, pre, 1,
                           cli_wall_now() + tf0_fmb_cap, deadline, heap_base)) {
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
      if (tptp_load_phase(g_tptp_raw_pre, 0, 1, 2, 0, 0, no_rel, deadline,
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
        r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                              sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                              0.20 * wall, deadline, options, heap_base);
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
  int fmb_keep = 0;
  if (!is_tff && !is_thf && options.fsr == 0 && options.sos == 0 && options.order == NULL) {
    if (fof_one_elt_sat(clauses, count) == 1 && fof_one_elt_claim_embedded(pre)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    fmb_keep = (count <= 2000) ? 1 : 0;
    if (tptp_run_fmb_slice_ex(clauses, count, pre, 0,
                              cli_wall_now() + fmin(3.5, 0.06 * wall), deadline, heap_base, fmb_keep)) {
      embedded_free(pre);
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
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
        r = epr_slice(clauses, count, pre, EPR_INSTGEN, cli_wall_now() + fmin(20.0, 0.10 * rem),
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
        tptp_resume_fmb_slice_ex(pre, 0, cli_wall_now() + fmin(3.0, 0.1 * wall), deadline, heap_base, 1)) {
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
    double rem = deadline - cli_wall_now();
    int fof_sine_first = (is_fof && count >= 4000) ? 1 : 0;
    if (fof_sine_first) {
      if (has_inc) {
        r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_INC,
                         cli_wall_now() + 0.16 * rem, deadline, options, heap_base);
        if (r != 0) {
          return tptp_status_from_r(r);
        }
      }
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_URR,
                            sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0],
                            0.07 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                            sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                            0.24 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP,
                          sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                          (fof_sine_first ? 0.16 : 0.26) * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    // 1.55 s and 0.7 s at a 15 s wall, paid by FOF_SUP_VAMP_XTRA below.
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_VCASC_LANES,
                          sizeof TPTP_VCASC_LANES / sizeof TPTP_VCASC_LANES[0],
                          0.11 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_VCASC2_LANES,
                          sizeof TPTP_VCASC2_LANES / sizeof TPTP_VCASC2_LANES[0],
                          0.05 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, TPTP_VORDER_DUAL_LANES,
                          sizeof TPTP_VORDER_DUAL_LANES / sizeof TPTP_VORDER_DUAL_LANES[0],
                          0.022 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_SINE,
                          sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0],
                          0.08 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    // Paid from TPTP_CFG_LPO_SOS, which proved no FOF problem in a traced run
    // of 3557 FOF/MIX problems, and on large FOF from SINE_TGT and SINE_REV.
    if (is_fof) {
      r = tptp_run_cfg_list(clauses, goals, count, TPTP_EPR_LANES,
                            sizeof TPTP_EPR_LANES / sizeof TPTP_EPR_LANES[0],
                            0.03 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (!fof_sine_first) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_URR,
                            sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0],
                            0.04 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (large_in && is_fof) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_TGT,
                       cli_wall_now() + 0.035 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (!fof_sine_first && has_inc && is_fof) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_INC,
                       cli_wall_now() + 0.10 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (!fof_sine_first && (large_in || (is_fof && count > 20))) {
      r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_SINE_XTRA,
                            sizeof FOF_SUP_SINE_XTRA / sizeof FOF_SUP_SINE_XTRA[0],
                            0.12 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (!huge_in && is_fof) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_UNFOLD,
                       cli_wall_now() + 0.04 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (!is_fof) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_LPO_SOS,
                       cli_wall_now() + 0.035 * rem, deadline, options, heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    if (large_in) {
      r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_REV,
                       cli_wall_now() + (is_fof ? 0.035 : 0.05) * rem, deadline, options,
                       heap_base);
      if (r != 0) {
        return tptp_status_from_r(r);
      }
    }
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_SINE_REV_SOS,
                     cli_wall_now() + 0.06 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg_list(clauses, goals, count, FOF_SUP_VAMP_XTRA,
                          sizeof FOF_SUP_VAMP_XTRA / sizeof FOF_SUP_VAMP_XTRA[0],
                          (large_in ? 0.02 : 0.035) * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    r = tptp_run_cfg(clauses, goals, count, &TPTP_CFG_AV,
                     cli_wall_now() + 0.015 * rem, deadline, options, heap_base);
    if (r != 0) {
      return tptp_status_from_r(r);
    }
    // Not for a climb that refuted its sizes deep past its constants (fmb_deep).
    if (pre != NULL && (g_fmb.resumable || g_fmb_wall_stopped) && !g_fmb_deep && cli_wall_now() < deadline &&
        !embedded_abort_requested()) {
      double fmb_cap = !g_cli_fof_conjecture ? 24.0 : 18.0;
      double fmb_frac = 0.20;
      double fmb_rem_frac = !g_cli_fof_conjecture ? 0.75 : 0.55;
      double fmb_more = fmin(fmb_cap, fmin(fmb_frac * wall, fmb_rem_frac * (deadline - cli_wall_now())));
      double fmb_end = cli_wall_now() + fmb_more;
      int ok = g_fmb.resumable
                 ? tptp_resume_fmb_slice(pre, 0, fmb_end, deadline, heap_base)
                 : tptp_run_fmb_slice(clauses, count, pre, 0, fmb_end, deadline, heap_base);
      if (ok) {
        return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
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

static int tptp_library_solve(WolframLibraryData libData, MArgument *args,
                              MArgument res, TptpSolveOptions options) {
  char *text = MArgument_getUTF8String(args[0]);
  double seconds = MArgument_getReal(args[1]);
  if (atomic_flag_test_and_set(&g_tptp_busy)) {
    libData->UTF8String_disown(text);
    return LIBRARY_FUNCTION_ERROR;
  }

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
  u64 saved_lost = g_fol_lost;
  int (*saved_abort)(void) = thvm_atp_abort_hook;
  double deadline = cli_wall_now() + seconds;
  const char *status = "ResourceOut";
  if (heap != MAP_FAILED) {
    prover_ctx.heap = heap;
    prover_ctx.heap_next = 1;
    thvm_set_current_ctx(&prover_ctx);
    g_embedded_heap_cells = cells;
    g_embedded_active = 1;
    g_tptp_lib = libData;
    g_embedded_cnf_abort = embedded_abort_requested;
    g_tptp_aborted = 0;
    g_tptp_abort_tick = 0;
    g_tptp_raw_pre = NULL;
    g_cli_probpath = "input";
    g_cli_want_proof = g_prov_on = g_tp_ren_on = 1;
    g_cli_fe_deadline = deadline;
    g_fol_lost = 0;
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
    tptp_completion_reset();
    thvm_atp_abort_hook = saved_abort;

    const char *proof = g_cli_prepass_proof != NULL ? g_cli_prepass_proof : "";
    FILE *stream = open_memstream(&output, &output_size);
    if (stream != NULL) {
      fprintf(stream, "%s\n", status);
      tp_unrename_write(stream, proof, strlen(proof));
      fclose(stream);
    }
    tptp_sys_free(g_tptp_raw_pre);
    g_tptp_raw_pre = NULL;
    tptp_reset();
    embedded_alloc_reset();
    g_tp_giveup_trap = NULL;
    g_tptp_lib = NULL;
    g_embedded_heap_cells = 0;
    prover_ctx.heap = NULL;
    thvm_set_current_ctx(saved_ctx);
    CURRENT_WNF_STATE = saved_wnf;
    munmap(heap, bytes);
  }
  thvm_heap_exhaust_jmp = saved_recovery;
  thvm_heap_exhausted = saved_exhausted;
  g_thvm_phase = saved_phase;
  g_fol_lost = saved_lost;
  libData->UTF8String_disown(text);
  atomic_flag_clear(&g_tptp_busy);

  const char *result = output != NULL ? output : "ResourceOut\n";
  mint n = (mint)(output != NULL ? output_size : strlen(result));
  const struct st_WolframNumericArrayLibrary_Functions *naf = libData->numericarrayLibraryFunctions;
  MNumericArray array;
  int err = naf->MNumericArray_new(MNumericArray_Type_UBit8, 1, &n, &array);
  if (err == LIBRARY_NO_ERROR) {
    memcpy(naf->MNumericArray_getData(array), result, (size_t)n);
    MArgument_setMNumericArray(res, array);
  }
  free(output);
  return err;
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve(WolframLibraryData libData,
                                         mint argc, MArgument *args,
                                         MArgument res) {
  (void)argc;
  return tptp_library_solve(libData, args, res, (TptpSolveOptions){.naming_threshold = -1});
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_fsr(WolframLibraryData libData,
                                             mint argc, MArgument *args,
                                             MArgument res) {
  (void)argc;
  mint fsr = MArgument_getInteger(args[2]);
  if (fsr < 0 || fsr > 2) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve(libData, args, res,
                            (TptpSolveOptions){.fsr = (int)fsr, .naming_threshold = -1});
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_mepo(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)argc;
  mint fsr = MArgument_getInteger(args[2]);
  mint limit = MArgument_getInteger(args[3]);
  if (fsr < 0 || fsr > 2 || limit < 1 || (u64)limit > UINT32_MAX) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve(libData, args, res,
                            (TptpSolveOptions){.relevance.mepo_limit = (u32)limit,
                                               .fsr = (int)fsr, .naming_threshold = -1});
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_sine(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)argc;
  mint fsr        = MArgument_getInteger(args[2]);
  double tol      = MArgument_getReal(args[3]);
  mint depth      = MArgument_getInteger(args[4]);
  mint generality = MArgument_getInteger(args[5]);
  if (fsr < 0 || fsr > 2 || !fof_sine_tolerance_ok(tol) ||
      depth < 0 || (u64)depth > UINT32_MAX ||
      generality < 0 || (u64)generality > UINT32_MAX) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  AtpSineOptions sine = {(float)tol, (u32)depth, (u32)generality};
  return tptp_library_solve(libData, args, res,
                            (TptpSolveOptions){.relevance.sine = &sine,
                                               .fsr = (int)fsr, .naming_threshold = -1});
}

static int tptp_library_solve_config(WolframLibraryData libData, mint argc,
                                     MArgument *args, MArgument res) {
  int ordered     = argc >= 11;
  int extended    = argc >= 14;
  int flagged     = argc >= 17;
  mint fsr        = MArgument_getInteger(args[2]);
  mint limit      = MArgument_getInteger(args[3]);
  double tol      = MArgument_getReal(args[4]);
  mint depth      = MArgument_getInteger(args[5]);
  mint generality = MArgument_getInteger(args[6]);
  mint sos        = MArgument_getInteger(args[7]);
  mint lpo        = ordered ? MArgument_getInteger(args[8]) : -1;
  mint precedence = ordered ? MArgument_getInteger(args[9]) : -1;
  mint boost      = ordered ? MArgument_getInteger(args[10]) : -1;
  mint strategy   = extended ? MArgument_getInteger(args[11]) : TPTP_STRATEGY_DEFAULT;
  mint select     = extended ? MArgument_getInteger(args[12]) : -1;
  mint avatar     = extended ? MArgument_getInteger(args[13]) : -1;
  mint flags      = flagged ? MArgument_getInteger(args[14]) : 0;
  u64  uflags     = (u64)flags;
  u64  flag_mask  = (1ull << 63) - 1ull;
  mint awr_age_raw = flagged ? MArgument_getInteger(args[15]) : 0;
  mint awr_wt      = flagged ? MArgument_getInteger(args[16]) : 0;
  u64  ext_flags   = (awr_age_raw >= 0) ? (((u64)awr_age_raw) >> 32) : ~0ull;
  mint awr_age     = (awr_age_raw >= 0) ? (mint)((u64)awr_age_raw & 0xFFFFFFFFull) : -1;
  if (fsr < 0 || fsr > 2 || limit < 0 || (u64)limit > UINT32_MAX ||
      (tol != 0.0 && (limit != 0 || !fof_sine_tolerance_ok(tol))) ||
      depth < 0 || (u64)depth > UINT32_MAX ||
      generality < 0 || (u64)generality > UINT32_MAX ||
      sos < (ordered ? -1 : 0) || sos > (extended ? 3 : ordered ? 2 : 1) || lpo < -1 || lpo > 1 ||
      precedence < -1 || precedence > FOF_SP_REVERSE_ARITY ||
      boost < -1 || boost > FOF_SPB_GOAL_THEN_UNITS ||
      strategy < TPTP_STRATEGY_DEFAULT || strategy > TPTP_STRATEGY_FINITE_MODEL ||
      select < -1 || select > CNF_SELECT_VAMP_2 || avatar < -1 || avatar > 2 ||
      flags < 0 || (uflags & ~flag_mask) != 0ull || (((uflags >> 5) & 3ull) > 2ull) ||
      (((uflags >> 10) & 7ull) > FOF_KWS_PRECEDENCE) || (((uflags >> 14) & 4095ull) > 4000ull) ||
      (((uflags >> 26) & 3ull) > 2ull) || (((uflags >> 28) & 3ull) > 2ull) ||
      (((uflags >> 32) & 3ull) > 2ull) || (((uflags >> 34) & 3ull) > 2ull) ||
      (((uflags >> 38) & 3ull) > 2ull) ||
      awr_age < 0 || ext_flags > 3ull ||
      awr_wt < 0 || (u64)awr_wt > UINT32_MAX ||
      (strategy == TPTP_STRATEGY_DEFAULT && (select >= 0 || avatar >= 0 || (uflags & ~((15ull << 32) | (1ull << 37) | (63ull << 56))) != 0ull || awr_age > 0 || awr_wt > 0 || (ext_flags & ~2ull) != 0ull)) ||
      (strategy == TPTP_STRATEGY_GOAL_PREDICATES && (limit > 0 || tol != 0.0))) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 nm_bits = (u32)((uflags >> 56) & 63ull);
  int nm_val = (nm_bits == 0u) ? -1 : (nm_bits == 63u) ? 0 : (int)nm_bits;
  AtpSineOptions sine = {(float)tol, (u32)depth, (u32)generality,
                         (u8)((uflags & (1ull << 37)) != 0ull), 0u};
  FofOrder order = {(int)lpo, (int)precedence, (int)boost};
  const int sos_modes[] = {0, FOF_SOS_DISABLED, FOF_SOS_ACTIVE_AXIOMS, FOF_SOS_ACTIVE_ALL, FOF_SOS_PASSIVE_AXIOMS};
  TptpSolveOptions options = {
    .relevance = {.mepo_limit = (u32)limit, .sine = tol != 0.0 ? &sine : NULL},
    .fsr = (int)fsr,
    .sos = sos_modes[sos + 1],
    .order = ordered ? &order : NULL,
    .strategy = (int)strategy,
    .select = (int)select,
    .avatar = (int)avatar,
    .sac = (u8)((uflags & (1ull << 30)) != 0ull),
    .tgt = (u8)((uflags & (1ull << 31)) != 0ull),
    .unfold_defs = (u8)((uflags & 1ull) != 0ull),
    .lrs = (u8)((uflags & 2ull) != 0ull),
    .discount_override = (uflags & 4ull) != 0ull ? (u8)((uflags & 8ull) != 0ull ? 2u : 1u) : 0u,
    .bsr = (u8)((uflags & 16ull) != 0ull),
    .urr = (u8)((uflags >> 5) & 3ull),
    .der = (u8)((uflags & 128ull) != 0ull),
    .cond = (u8)((uflags & (1ull << 36)) != 0ull),
    .bce = (u8)((uflags & (1ull << 62)) != 0ull),
    .no_br = (u8)((uflags & 256ull) != 0ull),
    .rev_pol = (u8)((uflags & 512ull) != 0ull),
    .kws = (u8)((uflags >> 10) & 7ull),
    .age_depth = (u8)((uflags & 8192ull) != 0ull),
    .fd_mode = (u8)((uflags >> 26) & 3ull),
    .bd_mode = (u8)((uflags >> 28) & 3ull),
    .fgj = (u8)(ext_flags & 1ull),
    .thf_comp = (u8)((ext_flags >> 1) & 1ull),
    .tfa_axioms = (u8)((uflags >> 32) & 3ull),
    .tff_guards = (u8)((uflags >> 34) & 3ull),
    .goal_tier_mode = (u8)((uflags >> 38) & 3ull),
    .s2a = (u32)((uflags >> 40) & 255ull),
    .slsq = (u32)((uflags >> 48) & 255ull),
    .nwc10 = (u32)((uflags >> 14) & 4095ull),
    .awr_age = (u32)awr_age,
    .awr_wt = (u32)awr_wt,
    .naming_threshold = nm_val,
  };
  return tptp_library_solve(libData, args, res, options);
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_options(WolframLibraryData libData,
                                                 mint argc, MArgument *args,
                                                 MArgument res) {
  if (argc != 8) {
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve_config(libData, argc, args, res);
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_ordering(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  if (argc != 11) {
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve_config(libData, argc, args, res);
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_strategy(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  if (argc != 14) {
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve_config(libData, argc, args, res);
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_extended(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  if (argc != 17) {
    return LIBRARY_FUNCTION_ERROR;
  }
  return tptp_library_solve_config(libData, argc, args, res);
}

EXTERN_C DLLEXPORT int thvm_wl_tptp_solve_completion(WolframLibraryData libData,
                                                     mint argc, MArgument *args,
                                                     MArgument res) {
  if (argc != 8) {
    return LIBRARY_FUNCTION_ERROR;
  }
  double seconds = MArgument_getReal(args[1]);
  mint steps = MArgument_getInteger(args[2]);
  mint mode = MArgument_getInteger(args[3]);
  mint other_weight = MArgument_getInteger(args[4]);
  mint lrs = MArgument_getInteger(args[5]);
  mint require_cone = MArgument_getInteger(args[6]);
  mint sine = MArgument_getInteger(args[7]);
  if (!isfinite(seconds) || seconds < 0.0 || steps <= 0 || (u64)steps > UINT32_MAX ||
      mode < 0 || mode > 2 || other_weight < 2 || (u64)other_weight > UINT32_MAX ||
      (lrs != 0 && lrs != 1) || (require_cone != 0 && require_cone != 1) ||
      (sine != 0 && sine != 1)) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  TptpCompletionOptions completion = {
    .steps = (u32)steps, .mode = (u8)mode, .other_weight = (u32)other_weight,
    .lrs = (u8)lrs, .require_cone = (u8)require_cone, .sine = (u8)sine,
  };
  return tptp_library_solve(libData, args, res,
                            (TptpSolveOptions){.completion = &completion, .naming_threshold = -1});
}
