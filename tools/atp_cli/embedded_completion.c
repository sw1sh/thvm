static void pr_die(const PrProblem *pr, const char *why, const char *at) {
  (void)pr;
  (void)at;
  tp_giveup(why);
}

#include "pr_reader.c"
#include "tptp_pr.c"

#define TP_COMPLETION_QUEUE_CAP 200000u
#define TP_COMPLETION_RSS_GROWTH (512LL << 20)

typedef struct {
  u32 steps;
  u32 other_weight;
  u8 mode;
  u8 lrs;
  u8 require_cone;
  u8 sine;
} TptpCompletionOptions;

// A solve may unwind through the library's recovery handler.
static struct {
  AtpState *state;
  FILE *stream;
  char *proof;
  char *curried_proof;
  size_t proof_len;
  long long rss_base;
  u32 polls;
  int exhausted;
} g_tptp_completion;

static int tptp_completion_poll(void) {
  if ((g_tptp_completion.polls++ & 0x3ffu) == 0u && g_tptp_completion.rss_base > 0) {
    long long rss = thvm_atp_live_rss_bytes();
    if (rss > g_tptp_completion.rss_base + TP_COMPLETION_RSS_GROWTH) {
      g_tptp_completion.exhausted = 1;
    }
  }
  return g_tptp_completion.exhausted || embedded_abort_requested();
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
}

static const char *tptp_completion_status(void) {
  if (cli_fe_late()) {
    return "Timeout";
  }
  return g_tptp_completion.exhausted ? "ResourceOut" : "GaveUp";
}

static const char *tptp_completion(FolClause **clauses, const u8 *conj, int count,
                                   double deadline, const TptpCompletionOptions *options) {
  // The equation encoding needs separate truth constants. A possible
  // one-element model rules out this translation as a refutation test.
  if (fof_one_elt_sat(clauses, count) != 0) {
    return tptp_completion_status();
  }
  TpProblem *tp = malloc(sizeof(*tp));
  if (tp == NULL) {
    return "ResourceOut";
  }
  tp->n_cls = tp->n_syms = tp->n_vars = 0;
  FofEquationGoals goals = fof_encode_axioms(tp, clauses, conj, count, 1, NULL);
  if (goals.count == 0) {
    return tptp_completion_status();
  }
  fof_encode_goal(tp, clauses, conj, &goals);
  free(goals.negative);
  fof_encode_signature(tp);
  tp_curry_wide(tp);
  cli_fe_check("equation encoding");
  int n_neg = 0;
  for (int i = 0; i < tp->n_cls; i++) {
    n_neg += tp->cls[i].neg;
  }
  if (options->sine && tp->n_cls - n_neg > (int)PR_MAX_EQNS) {
    tp_sine_select_cfg(tp, &TP_SINE_DEFAULT);
  }
  if (n_neg != 1 || tp->n_cls < 2 || tp->n_cls - n_neg > (int)PR_MAX_EQNS ||
      tp->n_syms > (int)PR_MAX_SYMS || tp->n_vars > (int)PR_MAX_VARS) {
    return tptp_completion_status();
  }
  for (int i = 0; i < tp->n_syms; i++) {
    if (tp->syms[i].arity > CURRY_ARITY_CAP) {
      return tptp_completion_status();
    }
  }
  tp_canon_input(tp);
  cli_fe_check("canonical equation input");
  size_t cone_cap = 1;
  for (int i = 0; i < tp->n_syms; i++) {
    cone_cap += strlen(tp->syms[i].name) + 1;
  }
  char *cone = malloc(cone_cap);
  if (cone == NULL) {
    return "ResourceOut";
  }
  int n_hit = tp_conj_syms(tp, cone);
  if (options->mode != 0u && options->require_cone && !tp_conj_cone_partial(n_hit, tp->n_syms)) {
    return tptp_completion_status();
  }
  prov_build_leaf_table(tp);
  char *text = tp_emit_pr(tp, "input");
  free(tp);
  PrProblem *pr = malloc(sizeof(*pr));
  KboConfig *ordering = malloc(sizeof(*ordering));
  if (pr == NULL || ordering == NULL) {
    return "ResourceOut";
  }
  pr_load_header(g_cli_probpath, text, pr);
  pr_load_terms(pr, text);
  free(text);
  cli_fe_check("completion input");
  *ordering = (KboConfig){
    .weights = pr->weights,
    .precedence = pr->precedence,
    .n_labels = pr->n_syms + PR_LABEL_BASE,
    .var_weight = 1u,
  };
  g_tptp_completion.rss_base = thvm_atp_live_rss_bytes();
  thvm_atp_abort_hook = tptp_completion_poll;
  AtpState *state = thvm_atp_init(ordering, options->steps);
  g_tptp_completion.state = state;
  if (state == NULL) {
    return "ResourceOut";
  }
  state->trace_pack = 1u;
  thvm_atp_set_tgt_weight(state, options->mode, options->other_weight);
  thvm_atp_set_use_lrs(state, options->lrs);
  thvm_atp_set_max_cp_queue(state, TP_COMPLETION_QUEUE_CAP);
  double remaining = deadline - cli_wall_now();
  if (remaining <= 0.0) {
    return "Timeout";
  }
  thvm_atp_set_wall_deadline(state, fmin(remaining, (double)(UINT64_MAX / 2u) * 1e-6));
  for (u32 i = 0; i < pr->n_eqns; i++) {
    cli_fe_check("completion axiom intake");
    thvm_atp_add_equation(state, pr->eq_l[i], pr->eq_r[i]);
  }
  if (!thvm_atp_set_goal(state, pr->goal_l, pr->goal_r)) {
    return "ResourceOut";
  }
  for (const char *name = cone; *name != '\0';) {
    size_t n = strcspn(name, " ");
    u32 label = pr_sym_find(pr, name, n);
    if (label != 0u) {
      thvm_atp_tgt_add_sym(state, label);
    }
    name += n + (name[n] == ' ');
  }
  free(cone);
  AtpStatus status = thvm_atp_run(state);
  if (status != ATP_PROVED) {
    if (cli_fe_late() || (status == ATP_TIMEOUT && state->wall_deadline_us > 0u &&
        atp_now_us() >= state->wall_deadline_us)) {
      return "Timeout";
    }
    return status == ATP_ABORTED || state->n_cps_dropped_qcap > 0u ? "ResourceOut" : "GaveUp";
  }
  g_tptp_completion.stream = open_memstream(&g_tptp_completion.proof, &g_tptp_completion.proof_len);
  if (g_tptp_completion.stream == NULL) {
    return "ResourceOut";
  }
  remaining = fmax(0.0, deadline - cli_wall_now());
  u64 now = atp_now_us();
  u64 proof_budget = (u64)fmin(remaining * 1e6, (double)(UINT64_MAX / 2u));
  CompletionProofOptions proof_options = {
    .path = g_cli_probpath, .deadline_us = now + proof_budget,
    .fof = 1, .resolve_deep = 1, .require_sources = 1, .abort_requested = tptp_completion_poll,
  };
  int ok = completion_write_proof(g_tptp_completion.stream, state, pr, proof_options);
  ok = fclose(g_tptp_completion.stream) == 0 && ok;
  g_tptp_completion.stream = NULL;
  if (!ok) {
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
