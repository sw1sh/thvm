#ifdef THVM_TPTP_EMBEDDED
static void pr_die(const PrProblem *pr, const char *why, const char *at) {
  (void)pr;
  (void)at;
  tp_giveup(why);
}

#include "pr_reader.c"
#include "tptp_pr.c"
#include "pr_transforms.c"
#endif

#define TP_COMPLETION_QUEUE_CAP 200000u
#define TP_COMPLETION_RSS_GROWTH (512LL << 20)
// Trace cap of a lane run: the search records to the default cap
// (ATP_MAX_TRACE) only, and a proof needs the lineage of every rule, so a
// lane raises the cap as FindProof --proof does (tools/atp_cli/main.c).
#define TP_COMPLETION_TRACE_CAP 16777216u

typedef struct {
  u32 steps;
  u32 other_weight;
  u8 mode;
  u8 lrs;
  u8 require_cone;
  u8 sine;
} TptpCompletionOptions;

typedef struct {
  const char *name;
  const char *sym_prec;
  const char *kws;
  u32 steps;
  u32 shuffle;
  u32 cp_weight_mode;
  u32 awr_age;
  u32 awr_wt;
  u32 max_cp_side;
  u32 other_weight;
  u32 cp_set_ir_budget;
  u32 auto_max_weight;
  u32 max_weight_slope;
  int twee_lhs_w;
  int twee_depth_w;
  u8  canon;
  u8  def_unfold;
  u8  equals_goal;
  u8  flatten_goal;
  u8  tgt_mode;
  u8  tgt_fold;
  u8  preset_wm;
  u8  use_lpo;
  u8  spb_goal;
  u8  use_mnf;
  u8  ground_join;
  u8  connectedness;
  u8  use_otter;
  u8  otter_raw;
  u8  ir_run_order;
  u8  otter_exit;
  u8  pop_rules_only;
  u8  mixmost_nf;
  u8  no_eager_sweep;
  u8  encompass_demod;
  u8  simpler_join;
  u8  lazy_ground_join;
  u8  backward_subsume;
  u8  backward_demod;
  u8  forward_subsume;
  u8  cp_set_interreduce;
  u8  orphan_murder;
  u8  lrs;
  u8  tgt_sel_mode;
  u8  require_cone;
  u8  sine;
  u8  use_w2_off;
  u8  kmz;            // PR_KMZ_*
  u8  bd_preordered;
  u8  narrow_queue;
  u8  lrs_lpd;        // Vampire lpd: discard a new CP over the LRS limits
  u8  lrs_lwlo;       // Vampire lwlo: the LRS limits weight alone
  u8  lrs_no_lrd;     // Vampire lrd=off: the limits never prune the queue
} TptpUeqLane;

static int tptp_pr_bin_label(Term t, u32 *lab) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u) {
    return 0;
  }
  *lab = term_ext(t);
  return 1;
}

static int tptp_pr_is_fvr(Term t, u32 *v) {
  if (term_tag(t) != TAG_FVR) {
    return 0;
  }
  *v = term_ext(t);
  return 1;
}

static int tptp_pr_app2_vars(Term t, u32 f, u32 a, u32 b) {
  u32 lab, x, y;
  return tptp_pr_bin_label(t, &lab) && lab == f &&
         tptp_pr_is_fvr(term_ctr_at(t, 0), &x) && x == a &&
         tptp_pr_is_fvr(term_ctr_at(t, 1), &y) && y == b;
}

static int tptp_pr_distrib_shape(Term big, Term sum, u32 *fo, u32 *go) {
  u32 f, g, g2, x, y, z;
  if (!tptp_pr_bin_label(big, &f) || !tptp_pr_bin_label(sum, &g) || f == g) {
    return 0;
  }
  Term a0 = term_ctr_at(big, 0), a1 = term_ctr_at(big, 1);
  Term s0 = term_ctr_at(sum, 0), s1 = term_ctr_at(sum, 1);
  if (tptp_pr_is_fvr(a0, &x) && tptp_pr_bin_label(a1, &g2) && g2 == g &&
      tptp_pr_is_fvr(term_ctr_at(a1, 0), &y) && tptp_pr_is_fvr(term_ctr_at(a1, 1), &z) &&
      x != y && x != z && y != z &&
      tptp_pr_app2_vars(s0, f, x, y) && tptp_pr_app2_vars(s1, f, x, z)) {
    *fo = f;
    *go = g;
    return 1;
  }
  if (tptp_pr_is_fvr(a1, &z) && tptp_pr_bin_label(a0, &g2) && g2 == g &&
      tptp_pr_is_fvr(term_ctr_at(a0, 0), &x) && tptp_pr_is_fvr(term_ctr_at(a0, 1), &y) &&
      x != y && x != z && y != z &&
      tptp_pr_app2_vars(s0, f, x, z) && tptp_pr_app2_vars(s1, f, y, z)) {
    *fo = f;
    *go = g;
    return 1;
  }
  return 0;
}

static int tptp_pr_otter_expands(const PrProblem *prp) {
  for (u32 e = 0; e < prp->n_eqns; e++) {
    u32 f = 0, g = 0;
    if ((tptp_pr_distrib_shape(prp->eq_l[e], prp->eq_r[e], &f, &g) ||
         tptp_pr_distrib_shape(prp->eq_r[e], prp->eq_l[e], &f, &g)) &&
        prp->precedence[f] > prp->precedence[g]) {
      return 1;
    }
  }
  return 0;
}

// A solve may unwind through the library's recovery handler.
static struct {
  AtpState *state;
  FILE *stream;
  char *proof;
  char *curried_proof;
  size_t proof_len;
  long long rss_base;
  u64 heap_meter_cells;
  u32 polls;
  int exhausted;
} g_tptp_completion;

// Process RSS less the resident pages of the embedded heap's first
// heap_meter_cells cells: the mapping bounds the heap, so the lane's RSS
// guard bounds the growth outside it (indexes, queues, trace arrays).
static long long tptp_completion_rss(void) {
  long long rss = thvm_atp_live_rss_bytes();
#ifndef _WIN32
  long pg = sysconf(_SC_PAGESIZE);
  size_t np = pg > 0 ? (size_t)(g_tptp_completion.heap_meter_cells * sizeof(Term) / (u64)pg) : 0u;
  unsigned char *vec = np > 0u ? malloc(np) : NULL;
  if (rss > 0 && vec != NULL && mincore((void *)HEAP, np * (size_t)pg, (void *)vec) == 0) {
    size_t res = 0;
    for (size_t i = 0; i < np; i++) {
      res += vec[i] & 1u;
    }
    rss -= (long long)res * pg;
  }
  free(vec);
#endif
  return rss;
}

static int tptp_completion_poll(void) {
  if ((g_tptp_completion.polls++ & 0x3ffu) == 0u && g_tptp_completion.rss_base > 0) {
    long long rss = tptp_completion_rss();
    // Proof-only trace entries (past the default cap) do not count, as in
    // the engine's own guard.
    if (g_tptp_completion.state != NULL) {
      rss -= (long long)g_tptp_completion.state->trace_x_bytes;
    }
    if (rss > g_tptp_completion.rss_base + TP_COMPLETION_RSS_GROWTH) {
      g_tptp_completion.exhausted = 1;
    }
  }
  return g_tptp_completion.exhausted || cli_fe_late();
}

static void tptp_completion_reset(void) {
  if (g_tptp_completion.stream != NULL) {
    fclose(g_tptp_completion.stream);
    g_tptp_completion.stream = NULL;
  }
  embedded_free_stream_buffer(g_tptp_completion.proof);
  embedded_free_stream_buffer(g_tptp_completion.curried_proof);
  g_tptp_completion.proof = NULL;
  g_tptp_completion.curried_proof = NULL;
  g_tptp_completion.proof_len = 0;
  if (g_tptp_completion.state != NULL) {
    completion_proof_reset(g_tptp_completion.state);
    thvm_atp_free(g_tptp_completion.state);
    g_tptp_completion.state = NULL;
  }
  g_tptp_completion.polls = 0;
  g_tptp_completion.rss_base = 0;
  g_tptp_completion.exhausted = 0;
  thvm_atp_set_twee_weights(-1, -1, -1);
  thvm_lpo_invalidate();
  thvm_kbo_invalidate();
  prov_reset_emitted();
}

static const char *tptp_completion_status(void) {
  if (cli_fe_late()) {
    return "Timeout";
  }
  return g_tptp_completion.exhausted ? "ResourceOut" : "GaveUp";
}

static void tptp_ueq_apply_wm(AtpState *s, const PrProblem *pr) {
  thvm_atp_set_selection_ratio(s, 51u);
  thvm_atp_set_use_rhs_interreduce(s, 1u);
  thvm_atp_set_use_unfailing_cp(s, 1u);
  thvm_atp_set_use_orphan_murder(s, 1u);
  thvm_atp_set_use_eager_orphan_sweep(s, 0u);
  thvm_atp_set_use_unorient_index(s, 1u);
  thvm_atp_set_use_lazy_normalize(s, 1u);
  thvm_atp_set_use_wm_demote(s, 1u);
  thvm_atp_set_use_pop_subsume(s, 1u);
  thvm_atp_set_use_eset_subsume(s, 1u);
  thvm_atp_set_use_flat_subsume(s, 1u);
  thvm_atp_set_use_drain_chainpos(s, 1u);
  thvm_atp_set_use_drain_revface(s, 1u);
  thvm_atp_set_use_queue_subsume(s, 0u);
  thvm_atp_set_use_emission_order(s, 1u);
  thvm_atp_set_use_intake_order(s, 1u);
  thvm_atp_set_use_mixmost_nf(s, 1u);
  thvm_atp_set_cp_weight_mode(s, ATP_CP_WEIGHT_MIX);
  thvm_atp_set_use_incr_ir(s, 1u);
  thvm_atp_set_use_cp_index(s, 1u);
  u32 mc_lab = 0u;
  for (u32 k = 0; k < pr->n_syms; k++) {
    u32 lab = k + PR_LABEL_BASE;
    if (pr->syms[k].arity != 0u) {
      continue;
    }
    if (mc_lab == 0u || pr->precedence[lab] < pr->precedence[mc_lab]) {
      mc_lab = lab;
    }
  }
  if (mc_lab != 0u) {
    thvm_atp_set_min_const_label(s, mc_lab);
  }
}

static void tptp_ueq_order(u32 *order, u32 count, u32 seed) {
  for (u32 i = 0u; i < count; i++) {
    order[i] = i;
  }
  if (seed) {
    for (u32 i = count; i > 1u; i--) {
      u32 j = cnf_shuffle_pick(&seed, i);
      u32 tmp = order[j];
      order[j] = order[i - 1u];
      order[i - 1u] = tmp;
    }
  }
}

static const char *tptp_ueq_run_lane_inner(int pure_ueq, FolClause **clauses,
                                           const u8 *conj, int count,
                                           double deadline, const TptpUeqLane *lane) {
  if (!pure_ueq && fof_one_elt_sat(clauses, count) != 0) {
    return tptp_completion_status();
  }
  // Direct goal-weighted completion also accepts mixed clauses. Decide
  // eligibility on the original units before the equational encoding.
  int shorten = cli_shorten_proof();
  if (shorten && !pure_ueq) {
    for (int i = 0; i < count; i++) {
      if (!fof_fd_unit(clauses[i])) {
        shorten = 0;
        break;
      }
    }
  }
  TpProblem *tp = malloc(sizeof(*tp));
  if (tp == NULL) {
    return "ResourceOut";
  }
  tp->n_cls = tp->n_syms = tp->n_vars = 0;
  tp_syms_reset(tp);
  g_curry_nfn = g_curry_dropped = 0;
  g_cli_equals_applied = 0;
  g_cli_defunfold_n = 0;
  g_prov_nunf = g_prov_ndef = g_prov_neqg = 0;
  free(g_prov_funnel);
  g_prov_funnel = NULL;
  g_prov_nfunnel = 0;
  g_fof_or_used = g_fof_eq_used = g_fof_not_used = g_fof_or_ncl = 0;
  FofEquationGoals goals = fof_encode_axioms(tp, clauses, conj, count, 1, NULL);
  if (goals.count == 0) {
    free(goals.negative);
    free(tp);
    return tptp_completion_status();
  }
  fof_encode_goal(tp, clauses, conj, &goals);
  free(goals.negative);
  fof_encode_signature(tp);
  if (lane->def_unfold > 0u) {
    tp_def_unfold(tp);
    if (lane->def_unfold >= 2u && g_cli_defunfold_n == 0) {
      free(tp);
      return "GaveUp";
    }
  }
  if (lane->equals_goal > 0u) {
    tp_equals_goal(tp);
    if (lane->equals_goal >= 2u && !g_cli_equals_applied) {
      free(tp);
      return "GaveUp";
    }
  }
  // The critical-goal queue differs from the greedy walk only on an existential goal.
  if (lane->narrow_queue && !g_cli_goal_existential) {
    free(tp);
    return "GaveUp";
  }
  tp_curry_wide(tp);
  cli_fe_check("equation encoding");
  int n_neg = 0;
  for (int i = 0; i < tp->n_cls; i++) {
    n_neg += tp->cls[i].neg;
  }
  if (lane->sine && tp->n_cls - n_neg > (int)PR_MAX_EQNS) {
    tp_sine_select_cfg(tp, &TP_SINE_DEFAULT);
    n_neg = 0;
    for (int i = 0; i < tp->n_cls; i++) {
      n_neg += tp->cls[i].neg;
    }
  }
  if (n_neg != 1 || tp->n_cls < 2 || tp->n_cls - n_neg > (int)PR_MAX_EQNS ||
      tp->n_syms > (int)PR_MAX_SYMS || tp->n_vars > (int)PR_MAX_VARS) {
    free(tp);
    return tptp_completion_status();
  }
  for (int i = 0; i < tp->n_syms; i++) {
    if (tp->syms[i].arity > CURRY_ARITY_CAP) {
      free(tp);
      return tptp_completion_status();
    }
  }
  if (lane->canon) {
    tp_canon_input(tp);
    cli_fe_check("canonical equation input");
  }
  u8 *conj_eqns = NULL;
  if (lane->tgt_mode > 0u) {
    conj_eqns = calloc((size_t)tp->n_cls + 1u, 1u);
    if (conj_eqns != NULL) {
      u32 ei = 0u;
      for (int i = 0; i < tp->n_cls; i++) {
        if (!tp->cls[i].neg) {
          conj_eqns[ei++] = (u8)(tp->cls[i].conj != 0);
        }
      }
    }
  }
  size_t cone_cap = 1;
  for (int i = 0; i < tp->n_syms; i++) {
    cone_cap += strlen(tp->syms[i].name) + 1;
  }
  char *cone = malloc(cone_cap);
  if (cone == NULL) {
    free(conj_eqns);
    free(tp);
    return "ResourceOut";
  }
  int n_hit = tp_conj_syms(tp, cone);
  if (lane->tgt_sel_mode != 0u && lane->require_cone && !tp_conj_cone_partial(n_hit, tp->n_syms)) {
    free(cone);
    free(conj_eqns);
    free(tp);
    return tptp_completion_status();
  }
  prov_build_leaf_table(tp);
  char *text = tp_emit_pr(tp, "input");
  free(tp);
  PrProblem *pr = malloc(sizeof(*pr));
  KboConfig *ordering = malloc(sizeof(*ordering));
  LpoConfig *lpo = malloc(sizeof(*lpo));
  if (pr == NULL || ordering == NULL || lpo == NULL) {
    free(text);
    free(cone);
    free(conj_eqns);
    free(pr);
    free(ordering);
    free(lpo);
    return "ResourceOut";
  }
  pr_load_header(g_cli_probpath, text, pr);
  pr_load_terms(pr, text);
  free(text);
  cli_fe_check("completion input");
  if (lane->tgt_mode > 0u) {
    pr_tgt_transform_ex(pr, lane->tgt_mode == 2u || lane->tgt_mode == 4u,
                        lane->tgt_mode == 3u || lane->tgt_mode == 4u,
                        lane->tgt_fold, conj_eqns);
  } else if (lane->flatten_goal) {
    pr_flatten_goal(pr);
  }
  free(conj_eqns);
  if (lane->sym_prec != NULL || lane->spb_goal) {
    pr_sym_prec(pr, lane->sym_prec, lane->spb_goal ? "1" : NULL);
    atp_precedence_floor_reserved(pr->precedence, pr->n_syms + PR_LABEL_BASE);
  }
  pr_kws(pr, lane->kws, lane->kmz);
  if (lane->otter_exit && !tptp_pr_otter_expands(pr)) {
    free(cone);
    free(pr);
    free(ordering);
    free(lpo);
    return "GaveUp";
  }
  *ordering = (KboConfig){
    .weights = pr->weights,
    .precedence = pr->precedence,
    .n_labels = pr->n_syms + PR_LABEL_BASE,
    .var_weight = 1u,
  };
  *lpo = (LpoConfig){
    .precedence = pr->precedence,
    .n_labels = pr->n_syms + PR_LABEL_BASE,
  };
  g_tptp_completion.rss_base = tptp_completion_rss();
  thvm_atp_abort_hook = tptp_completion_poll;
  u32 max_steps = lane->steps > 0u ? lane->steps : 500000u;
  AtpState *state = thvm_atp_init(ordering, max_steps);
  g_tptp_completion.state = state;
  if (state == NULL) {
    free(cone);
    free(pr);
    free(ordering);
    free(lpo);
    return "ResourceOut";
  }
  state->trace_pack = 1u;
  // Entries past the default cap are proof-only: the search treats them as
  // absent, so the raised cap leaves the search as it was.
  if (state->t_max < TP_COMPLETION_TRACE_CAP) {
    state->t_max = TP_COMPLETION_TRACE_CAP;
  }
  if (lane->preset_wm) {
    tptp_ueq_apply_wm(state, pr);
  }
  if (lane->use_lpo) {
    thvm_atp_set_lpo(state, lpo);
  }
  if (lane->twee_lhs_w > 0 || lane->twee_depth_w > 0) {
    thvm_atp_set_twee_weights(lane->twee_lhs_w > 0 ? lane->twee_lhs_w : 4, 1,
                              lane->twee_depth_w > 0 ? lane->twee_depth_w : 2);
  }
  if (lane->cp_weight_mode != 0xffu) {
    thvm_atp_set_cp_weight_mode(state, lane->cp_weight_mode);
  }
  if (lane->use_w2_off) {
    thvm_atp_set_w2(state, 0u, 0u);
  }
  if (lane->orphan_murder == 1u) {
    thvm_atp_set_use_orphan_murder(state, 0u);
  } else if (lane->orphan_murder == 2u) {
    thvm_atp_set_use_orphan_murder(state, 1u);
  }
  if (lane->encompass_demod) {
    state->use_encompass_demod = 1u;
  }
  if (lane->simpler_join) {
    state->use_simpler_join = lane->simpler_join;
  }
  if (lane->lazy_ground_join) {
    thvm_atp_set_use_lazy_ground_join(state, 1u);
    thvm_atp_set_use_ground_join(state, 0u);
  } else if (lane->ground_join) {
    thvm_atp_set_use_ground_join(state, 1u);
  }
  if (lane->connectedness) {
    thvm_atp_set_use_connectedness(state, 1u);
  }
  if (lane->auto_max_weight > 0u) {
    thvm_atp_set_auto_max_cp_weight(state, lane->auto_max_weight);
    if (lane->max_weight_slope > 0u) {
      state->auto_max_cp_weight_slope = lane->max_weight_slope;
    }
  }
  if (lane->use_otter) {
    thvm_atp_set_use_otter(state, 1u);
  }
  if (lane->otter_raw) {
    thvm_atp_set_use_otter_raw(state, 1u);
  }
  if (lane->ir_run_order) {
    thvm_atp_set_use_ir_run_order(state, 1u);
  }
  if (lane->pop_rules_only) {
    state->use_pop_rules_only = 1u;
  }
  if (lane->mixmost_nf) {
    thvm_atp_set_use_mixmost_nf(state, 1u);
  }
  if (lane->no_eager_sweep) {
    thvm_atp_set_use_eager_orphan_sweep(state, 0u);
  }
  if (lane->backward_subsume) {
    thvm_atp_set_use_bwd_subsume(state, 1u);
  }
  if (lane->backward_demod) {
    thvm_atp_set_use_bwd_demod(state, 1u);
  }
  if (lane->bd_preordered) {
    thvm_atp_set_use_bd_preordered(state, 1u);
  }
  if (lane->forward_subsume) {
    thvm_atp_set_use_fwd_subsume(state, 1u);
  }
  if (lane->cp_set_interreduce) {
    thvm_atp_set_cp_set_interreduce(state, 1u);
    if (lane->cp_set_ir_budget > 0u) {
      state->cp_set_ir_budget = lane->cp_set_ir_budget;
    }
  }
  if (lane->awr_age > 0u && lane->awr_wt > 0u) {
    thvm_atp_set_selection_ratio(state, lane->awr_age + lane->awr_wt);
    state->fifo_age_part = lane->awr_age;
  }
  if (lane->max_cp_side > 0u) {
    thvm_atp_set_max_cp_side(state, lane->max_cp_side);
  }
  if (lane->tgt_sel_mode > 0u) {
    thvm_atp_set_tgt_weight(state, lane->tgt_sel_mode,
                            lane->other_weight >= 2u ? lane->other_weight : 4u);
  }
  if (lane->lrs) {
    thvm_atp_set_use_lrs(state, 1u);
    if ((lane->lrs_lpd | lane->lrs_lwlo | lane->lrs_no_lrd) != 0u) {
      thvm_atp_set_lrs_deletes(state, lane->lrs_lpd, !lane->lrs_no_lrd, lane->lrs_lwlo);
    }
  }
  thvm_atp_set_max_cp_queue(state, TP_COMPLETION_QUEUE_CAP);
  // Without a collector the lane's allocations fill the embedded heap: a
  // budget ends the run first (tptp_ueq_run_lane collects when it can).
  if (g_embedded_heap_cells > 0u && !gc_enabled()) {
    thvm_atp_set_max_alloc(state, (g_embedded_heap_cells * 3u) / 4u);
  }
  double remaining = deadline - cli_wall_now();
  if (remaining <= 0.0) {
    free(cone);
    free(pr);
    free(ordering);
    free(lpo);
    return "Timeout";
  }
  double cap_sec = fmin(remaining, (double)(UINT64_MAX / 2u) * 1e-6);
  thvm_atp_set_wall_deadline(state, cap_sec);
  if (lane->use_lpo) {
    thvm_atp_arm_lpo_wall(cap_sec);
  }
  // The trace id of each fresh symbol's definition, for the proof's fold
  // steps (cli_def_trace_of), recorded at the feed as the bench does.
  for (u32 i = 0; i < PR_MAX_SYMS; i++) {
    pr->sym_def_trace[i] = ATP_TRACE_NONE;
  }
  u32 order[PR_MAX_EQNS];
  tptp_ueq_order(order, pr->n_eqns, lane->shuffle);
  for (u32 k = 0; k < pr->n_eqns; k++) {
    u32 i = order[k];
    cli_fe_check("completion axiom intake");
    u32 nt0 = state->n_trace;
    thvm_atp_add_equation(state, pr->eq_l[i], pr->eq_r[i]);
    if (pr->eq_def[i] >= PR_LABEL_BASE && state->n_trace > nt0) {
      pr->sym_def_trace[pr->eq_def[i] - PR_LABEL_BASE] = nt0;
    }
  }
  int goal_non_ground = !pr_flat_term_ground(pr->goal_l) || !pr_flat_term_ground(pr->goal_r);
  if (lane->use_mnf == 1u || (lane->preset_wm && !goal_non_ground && lane->use_mnf != 2u)) {
    thvm_atp_set_use_mnf(state, 1u);
  }
  if (goal_non_ground) {
    thvm_atp_set_record_narrow(state, 1u);
    if (lane->narrow_queue) {
      thvm_atp_set_use_narrow_queue(state, 1u);
    }
    if (!thvm_atp_set_goal_existential(state, pr->goal_l, pr->goal_r)) {
      free(cone);
      free(pr);
      free(ordering);
      free(lpo);
      return "ResourceOut";
    }
  } else {
    if (!thvm_atp_set_goal(state, pr->goal_l, pr->goal_r)) {
      free(cone);
      free(pr);
      free(ordering);
      free(lpo);
      return "ResourceOut";
    }
  }
  if (lane->tgt_sel_mode > 0u) {
    for (const char *name = cone; *name != '\0';) {
      size_t n = strcspn(name, " ");
      u32 label = pr_sym_find(pr, name, n);
      if (label != 0u) {
        thvm_atp_tgt_add_sym(state, label);
      }
      name += n + (name[n] == ' ');
    }
  }
  free(cone);
  AtpStatus status = thvm_atp_run(state);
  if (getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp completion %s: %u selections, %u critical pair enqueues\n",
            lane->name, state->cp_select_count, state->cp_seq_next);
  }
  if (status != ATP_PROVED) {
    const char *ret;
    if (cli_fe_late() || (status == ATP_TIMEOUT && state->wall_deadline_us > 0u &&
        atp_now_us() >= state->wall_deadline_us)) {
      ret = "Timeout";
    } else {
      ret = status == ATP_ABORTED || state->n_cps_dropped_qcap > 0u ? "ResourceOut" : "GaveUp";
    }
    if (getenv("THVM_ATP_VERBOSE") != NULL) {
      fprintf(stderr, "TPTP: lane %s engine status %d: budget_out=%u heap_full=%u n_trace=%u\n",
              lane->name, (int)status, state->budget_out, state->heap_full, state->n_trace);
    }
    free(pr);
    free(ordering);
    free(lpo);
    return ret;
  }
  g_tptp_completion.stream = open_memstream(&g_tptp_completion.proof, &g_tptp_completion.proof_len);
  if (g_tptp_completion.stream == NULL) {
    free(pr);
    free(ordering);
    free(lpo);
    return "ResourceOut";
  }
  remaining = fmax(0.0, deadline - cli_wall_now());
  u64 now = atp_now_us();
  u64 proof_budget = (u64)fmin(remaining * 1e6, (double)(UINT64_MAX / 2u));
  CompletionProofOptions proof_options = {
    .path = g_cli_probpath, .deadline_us = now + proof_budget,
    .shorten = shorten,
    .fof = 1, .resolve_deep = 1, .require_sources = 1, .abort_requested = tptp_completion_poll,
  };
  prov_reset_emitted();
  int ok = completion_write_proof(g_tptp_completion.stream, state, pr, proof_options);
  ok = fclose(g_tptp_completion.stream) == 0 && ok;
  g_tptp_completion.stream = NULL;
  free(pr);
  free(ordering);
  free(lpo);
  if (!ok) {
    if (getenv("THVM_ATP_VERBOSE") != NULL) {
      fprintf(stderr, "TPTP: lane %s proof withheld: %s\n", lane->name,
              g_cli_n_unjust > 0u ? g_cli_unjust_what : "no goal reaches $false");
    }
    return tptp_completion_status();
  }
  if (g_curry_nfn > 0) {
    size_t len = g_tptp_completion.proof_len;
    g_tptp_completion.curried_proof = g_tptp_completion.proof;
    g_tptp_completion.proof = NULL;
    g_tptp_completion.stream = open_memstream(&g_tptp_completion.proof, &g_tptp_completion.proof_len);
    if (g_tptp_completion.stream == NULL) {
      return "ResourceOut";
    }
    tp_uncurry_write(g_tptp_completion.stream, g_tptp_completion.curried_proof, len);
    ok = fclose(g_tptp_completion.stream) == 0;
    g_tptp_completion.stream = NULL;
    if (!ok) {
      return "ResourceOut";
    }
  }
  char *proof = g_tptp_completion.proof;
  g_tptp_completion.proof = NULL;
  g_cli_prepass_proof = embedded_copy_proof(proof);
  return g_cli_prepass_proof == NULL ? "ResourceOut" :
         g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
}

static const char *tptp_ueq_run_lane(int pure_ueq, FolClause **clauses,
                                     const u8 *conj, int count,
                                     double deadline, const TptpUeqLane *lane) {
  u64 heap_base = HEAP_NEXT;
  // The lane collects the embedded heap past heap_base, as FindProof's
  // engine collects its own: its run is bounded by its live set, not by
  // everything it allocates.
  GcLane gc_lane = {0};
  volatile int lane_gc = gc_embedded_lane_begin(heap_base, g_embedded_heap_cells, &gc_lane);
  // The lane's permanent tail holds proof-only trace entries, which the
  // guard discounts through trace_x_bytes instead.
  g_tptp_completion.heap_meter_cells = lane_gc ? gc_lane.perm_lo : g_embedded_heap_cells;
  jmp_buf *saved_giveup = g_tp_giveup_trap;
  jmp_buf *saved_exhaust = thvm_heap_exhaust_jmp;
  double saved_fe = g_cli_fe_deadline;
  jmp_buf lane_jb;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &lane_jb;
#ifndef THVM_TPTP_EMBEDDED
  jmp_buf *saved_pr = g_pr_die_trap;
  g_pr_die_trap = &lane_jb;
#endif
  thvm_heap_exhausted = 0;
  g_cli_fe_deadline = deadline;
  const char *ret;
  if (setjmp(lane_jb) == 0) {
    ret = tptp_ueq_run_lane_inner(pure_ueq, clauses, conj, count, deadline, lane);
  } else {
    ret = cli_fe_late() ? "Timeout" :
          thvm_heap_exhausted || g_tptp_completion.exhausted ? "ResourceOut" : "GaveUp";
  }
#ifndef THVM_TPTP_EMBEDDED
  g_pr_die_trap = saved_pr;
#endif
  tptp_completion_reset();
  // An LPO lane armed the comparator's wall (thvm_atp_arm_lpo_wall); left armed, its passed
  // deadline would cut short every LPO comparison of the steps after it.
  thvm_atp_arm_lpo_wall(0.0);
  if (lane_gc) {
    gc_embedded_lane_end(&gc_lane);
  }
  HEAP_NEXT = heap_base;
  thvm_heap_exhausted = 0;
  g_tp_giveup_trap = saved_giveup;
  thvm_heap_exhaust_jmp = saved_exhaust;
  g_cli_fe_deadline = saved_fe;
  return ret;
}

static const char *tptp_completion(FolClause **clauses, const u8 *conj, int count,
                                   double deadline, const TptpCompletionOptions *options) {
  TptpUeqLane lane = {
    .name = "goal-weighted",
    .steps = options->steps,
    .cp_weight_mode = 0xffu,
    .other_weight = options->other_weight,
    .canon = 1u,
    .tgt_sel_mode = options->mode,
    .lrs = options->lrs,
    .require_cone = options->require_cone,
    .sine = options->sine,
  };
  return tptp_ueq_run_lane(0, clauses, conj, count, deadline, &lane);
}
