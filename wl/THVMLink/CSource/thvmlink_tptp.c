#include <ctype.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>

static WolframLibraryData g_tptp_lib;
static atomic_flag g_tptp_busy = ATOMIC_FLAG_INIT;
static int g_tptp_aborted;
static u32 g_tptp_abort_tick;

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

#include "../../../tools/atp_cli/embedded_alloc_on.h"
#include "../../../tools/atp_cli/tptp_include.c"
#include "../../../tools/atp_cli/tptp_ueq.c"
#include "../../../tools/atp_cli/curry.c"
#include "../../../tools/atp_cli/canon_input.c"
#include "../../../tools/atp_cli/fof_read.c"
#include "../../../tools/atp_cli/fof_prepass.c"
#include "../../../tools/atp_cli/provenance.c"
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
#include "../../../tools/atp_cli/embedded_alloc_off.h"

static void tptp_reset(void) {
  i10_reset();
  g_i10_tff = 0;
  g_i10_alloc_tick = 0;
  g_tfa_axiom_mode = 0;
  g_tff_sort_guards = 0;
  tff_native_reset();
  g_tv_cert = NULL;
  g_te_out = (TpBuf){0};
  g_tff_proof_out = (TpBuf){0};
  g_th_out = (TpBuf){0};
  g_th_head = (TpBuf){0};
  g_th_note_rec = g_th_note_src = NULL;
  g_th_nnote = 0;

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
  g_prov_trivial_cnf = -1;
  g_prov_newsym_seen = NULL;
  g_prov_newsym_cap = 0;
  g_oe_form = NULL;
  g_oe_nform = g_oe_cap = 0;
  g_oe_key = NULL;
  g_oe_val = NULL;
  g_oe_nvar = 0;
  g_curry_fn = NULL;
  g_curry_ar = NULL;
  g_curry_nfn = g_curry_dropped = 0;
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
  u8  no_br;              // 1 disable binary resolution
  u8  rev_pol;            // 1 reverse polarity in literal selection
  u8  kws;                // KBO weight scheme (0..4)
  u8  age_depth;          // 1 derivation-depth age queue
  u8  fd_mode;            // forward demodulation: 0 all, 1 preordered, 2 off
  u8  bd_mode;            // backward demodulation: 0 all, 1 preordered, 2 off
  u8  tfa_axioms;         // TFA theory axioms: 0 all, 1 order only, 2 none
  u8  tff_guards;         // TF0 nonmonotonic sort encoding: 0 tags, 1 guard predicates, 2 native
  u8  goal_tier_mode;     // 0 engine default, 1 off, 2 on
  u32 s2a;                // sine_to_age coefficient (0 = off)
  u32 slsq;               // sine_level_split_queue cutoff (0 = off)
  u32 nwc10;              // non-goal weight coefficient x10 (0 = default)
  u32 awr_age;
  u32 awr_wt;
  const TptpCompletionOptions *completion;
} TptpSolveOptions;

enum {
  TPTP_STRATEGY_DEFAULT,
  TPTP_STRATEGY_RESOLUTION,
  TPTP_STRATEGY_GOAL_PREDICATES,
  TPTP_STRATEGY_SUPERPOSITION,
};

static const char *tptp_solve(const char *text, double deadline, TptpSolveOptions options) {
  char *pre = tp_preprocess(g_cli_probpath, text);
  cli_fe_check("TPTP preprocessing");
  FofRelevance relevance = options.relevance;
  int plain_tff = 0;
  g_tfa_axiom_mode = (int)options.tfa_axioms;
  g_tff_sort_guards = (int)options.tff_guards;
  if (thf_has_record(pre)) {
    g_tp_has_inc = 0;
    pre = thf_encode(pre);
    if (g_cli_thf_trivial_sat) {
      embedded_free(pre);
      return "Satisfiable";
    }
  } else if (tff_has_record(pre)) {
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
    plain_tff = !g_cli_tfa && !g_cli_tf1;
  }
  cli_fe_check("TPTP translation");
  if (g_cli_prepass_proof != NULL) {
    return "Theorem";
  }
  pre = tp_unquote_names(pre);
  tp_shorten_names(pre);

  FolClause **clauses;
  u8 *goals;
  int count;
  tp_fof_load(pre, &clauses, &goals, &count);
  embedded_free(pre);
  const char *proved = g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable";
  if (g_cli_fof_trivial) {
    return g_cli_prepass_proof != NULL ? proved : "GaveUp";
  }
  if (options.completion != NULL) {
    return tptp_completion(clauses, goals, count, deadline, options.completion);
  }

  int ranked = relevance.sine != NULL || relevance.mepo_limit > 0;
  if (options.strategy != TPTP_STRATEGY_DEFAULT || ranked) {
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

  double lane_end = cli_wall_now();
  double lane_wall = deadline - lane_end;
  double pred_wall = plain_tff ? fmin(1.0, 0.1 * lane_wall) : 0.0;
  u64 heap_base = HEAP_NEXT;
  size_t variants = sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0];
  for (size_t lane = pred_wall > 0.0 ? 0u : 1u; lane <= variants + 1u; lane++) {
    FofPpCfg cfg = lane == 0 ? FOF_SUP_PREDICATES :
                   lane == 1 ? FOF_PREPASS : FOF_SUP_SCHEDULE[lane - 2];
    if (lane == 0) {
      lane_end += pred_wall;
    } else if (lane == 1) {
      lane_end += 0.4 * lane_wall - pred_wall;
    } else {
      lane_end += 0.6 * lane_wall / (double)variants;
    }
    if (lane == variants + 1u) {
      lane_end = deadline;
    }
    g_cli_main_t0 = cli_wall_now();
    g_cli_wall_sec = lane_end - g_cli_main_t0;
    if (g_cli_wall_sec <= 0.0) {
      continue;
    }
    g_cli_fe_deadline = lane_end;
    cfg.share = 1.0;
    cfg.fsr = options.fsr;
    cfg.sos = options.sos;
    fof_apply_order(&cfg, options.order);
    u64 lost = g_fol_lost;
    int result = fof_clausal_prepass(clauses, goals, count, &cfg);
    g_fol_lost = lost;
    HEAP_NEXT = heap_base;
    thvm_kbo_invalidate();
    if (result == 1 && g_cli_prepass_proof != NULL) {
      return proved;
    }
    if (result == 2) {
      return g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable";
    }
    if (embedded_abort_requested()) {
      return "Timeout";
    }
  }
  return cli_wall_now() >= deadline ? "Timeout" : "GaveUp";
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
  const u64 cells = 1ull << 25;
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
               thvm_heap_exhausted || g_tptp_completion.exhausted ? "ResourceOut" : "Error";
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
  return tptp_library_solve(libData, args, res, (TptpSolveOptions){0});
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
  return tptp_library_solve(libData, args, res, (TptpSolveOptions){.fsr = (int)fsr});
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
                            (TptpSolveOptions){.relevance.mepo_limit = (u32)limit, .fsr = (int)fsr});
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
                            (TptpSolveOptions){.relevance.sine = &sine, .fsr = (int)fsr});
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
  u64  flag_mask  = (1ull << 56) - 1ull;
  mint awr_age    = flagged ? MArgument_getInteger(args[15]) : 0;
  mint awr_wt     = flagged ? MArgument_getInteger(args[16]) : 0;
  if (fsr < 0 || fsr > 2 || limit < 0 || (u64)limit > UINT32_MAX ||
      (tol != 0.0 && (limit != 0 || !fof_sine_tolerance_ok(tol))) ||
      depth < 0 || (u64)depth > UINT32_MAX ||
      generality < 0 || (u64)generality > UINT32_MAX ||
      sos < (ordered ? -1 : 0) || sos > (extended ? 3 : ordered ? 2 : 1) || lpo < -1 || lpo > 1 ||
      precedence < -1 || precedence > FOF_SP_REVERSE_ARITY ||
      boost < -1 || boost > FOF_SPB_GOAL_THEN_UNITS ||
      strategy < TPTP_STRATEGY_DEFAULT || strategy > TPTP_STRATEGY_SUPERPOSITION ||
      select < -1 || select > CNF_SELECT_NEG_EQ_LARGEST_ANY || avatar < -1 || avatar > 2 ||
      flags < 0 || (uflags & ~flag_mask) != 0ull || (((uflags >> 5) & 3ull) > 2ull) ||
      (((uflags >> 10) & 7ull) > FOF_KWS_PRECEDENCE) || (((uflags >> 14) & 4095ull) > 4000ull) ||
      (((uflags >> 26) & 3ull) > 2ull) || (((uflags >> 28) & 3ull) > 2ull) ||
      (((uflags >> 32) & 3ull) > 2ull) || (((uflags >> 34) & 3ull) > 2ull) ||
      (((uflags >> 38) & 3ull) > 2ull) ||
      awr_age < 0 || (u64)awr_age > UINT32_MAX ||
      awr_wt < 0 || (u64)awr_wt > UINT32_MAX ||
      (strategy == TPTP_STRATEGY_DEFAULT && (select >= 0 || avatar >= 0 || (uflags & ~((15ull << 32) | (1ull << 37))) != 0ull || awr_age > 0 || awr_wt > 0)) ||
      (strategy == TPTP_STRATEGY_GOAL_PREDICATES && (limit > 0 || tol != 0.0))) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  AtpSineOptions sine = {(float)tol, (u32)depth, (u32)generality,
                         (u8)((uflags & (1ull << 37)) != 0ull)};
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
    .no_br = (u8)((uflags & 256ull) != 0ull),
    .rev_pol = (u8)((uflags & 512ull) != 0ull),
    .kws = (u8)((uflags >> 10) & 7ull),
    .age_depth = (u8)((uflags & 8192ull) != 0ull),
    .fd_mode = (u8)((uflags >> 26) & 3ull),
    .bd_mode = (u8)((uflags >> 28) & 3ull),
    .tfa_axioms = (u8)((uflags >> 32) & 3ull),
    .tff_guards = (u8)((uflags >> 34) & 3ull),
    .goal_tier_mode = (u8)((uflags >> 38) & 3ull),
    .s2a = (u32)((uflags >> 40) & 255ull),
    .slsq = (u32)((uflags >> 48) & 255ull),
    .nwc10 = (u32)((uflags >> 14) & 4095ull),
    .awr_age = (u32)awr_age,
    .awr_wt = (u32)awr_wt,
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
  return tptp_library_solve(libData, args, res, (TptpSolveOptions){.completion = &completion});
}
