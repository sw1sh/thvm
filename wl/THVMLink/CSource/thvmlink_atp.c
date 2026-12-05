// thvmlink_atp.c -- ATP-related LibraryLink entries.
//
// Sibling of thvmlink.c; included via `#include "thvmlink_atp.c"`
// so the single-TU build is preserved.  Exports:
//
//   thvm_wl_term_new_ctr          -- 8.7c CTR-builder for the WL
//                                    encoder.
//   thvm_wl_atp_run               -- 8.7b universal-goal runner.
//   thvm_wl_atp_run_existential   -- 8.9e narrow-mode runner that
//                                    extracts witness bindings.
//   thvm_wl_atp_run_all_witnesses -- 9.1c multi-witness DFS.
//   thvm_wl_atp_run_file          -- 9.2 .pr file driver.
//
// All entries assume `thvmlink.c` has already pulled in
// `../../../src/thvm.c` (so `Term`, `AtpState`, KBO/LPO, etc., are
// in scope).

// Forward WL Abort[] / TimeConstrained[] into the ATP engine.  The C
// saturation loop is otherwise uninterruptible; it polls
// thvm_atp_abort_hook, which we point at the current evaluation's
// AbortQ for the duration of a run so a host abort returns promptly.
#ifdef __APPLE__
#include <pthread.h>
#include <sys/qos.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_act.h>
#include <mach/thread_policy.h>
#endif
#include <time.h>
static WolframLibraryData g_atp_abort_libData = NULL;
static int atp_abort_cb(void) {
  return (g_atp_abort_libData != NULL) ? g_atp_abort_libData->AbortQ() : 0;
}

static int atp_sine_abort(void *context) {
  return ((WolframLibraryData)context)->AbortQ();
}

EXTERN_C DLLEXPORT int thvm_wl_atp_sine_select(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)argc;
  MTensor input  = MArgument_getMTensor(args[0]);
  mint len      = libData->MTensor_getFlattenedLength(input);
  const mint *v = libData->MTensor_getIntegerData(input);
  double tol    = MArgument_getReal(args[1]);
  mint depth    = MArgument_getInteger(args[2]);
  mint gen      = MArgument_getInteger(args[3]);
  if (len < 5 || len >= UINT32_MAX || v[0] < 0 || v[0] > len ||
      v[1] < 2 || v[1] > len - 3 || (!isfinite(tol) || (tol != -1.0 && tol < 1.0)) ||
      depth < 0 || depth > UINT32_MAX || gen < 0 || gen > UINT32_MAX) {
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 nsyms  = (u32)v[0];
  u32 nunits = (u32)v[1];
  mint start = (mint)nunits + 3;
  mint ns    = len - start;
  if (v[2] != 0 || v[start - 1] != ns) {
    return LIBRARY_FUNCTION_ERROR;
  }
  for (mint i = 3; i < start; i++) {
    if (v[i] < v[i - 1] || v[i] > ns) {
      return LIBRARY_FUNCTION_ERROR;
    }
  }
  for (mint i = start; i < len; i++) {
    if (v[i] < 0 || v[i] >= nsyms) {
      return LIBRARY_FUNCTION_ERROR;
    }
  }
  u32 *rows = malloc((size_t)(len - 2) * sizeof(u32));
  u8 *bits  = calloc((size_t)nunits * 2u, sizeof(u8));
  if (rows == NULL || bits == NULL) {
    free(rows);
    free(bits);
    return LIBRARY_MEMORY_ERROR;
  }
  for (mint i = 2; i < len; i++) {
    rows[i - 2] = (u32)v[i];
  }
  bits[nunits - 1u] = 1u;
  u8 *selected = bits + nunits;
  AtpSineInput data = {rows, rows + nunits + 1u, bits, nunits, nsyms};
  AtpSineOptions opts = {(float)tol, (u32)depth, (u32)gen};
  int ok = atp_sine_select(&data, opts, selected, atp_sine_abort, libData);
  free(rows);
  int err = LIBRARY_FUNCTION_ERROR;
  if (ok) {
    MTensor out;
    mint dim = (mint)nunits - 1;
    err = libData->MTensor_new(MType_Integer, 1, &dim, &out);
    if (err == LIBRARY_NO_ERROR) {
      mint *result = libData->MTensor_getIntegerData(out);
      for (mint i = 0; i < dim; i++) {
        result[i] = selected[i];
      }
      MArgument_setMTensor(res, out);
    }
  }
  free(bits);
  return err;
}

// THVM_ATP_RECYCLE_DEBUG companion: attribute every thvm_wl_atp_run_proof
// exit (status + shape on success, a tag on each early-error return) so a
// silently-$Failed WL call can be discriminated from stderr alone.
static int atp_rp_dbg(void) {
  static int v = -1;
  if (v < 0) v = getenv("THVM_ATP_RECYCLE_DEBUG") ? 1 : 0;
  return v;
}
#define ATP_RP_ERR(tag)                                                    \
  do {                                                                     \
    if (atp_rp_dbg()) {                                                    \
      fprintf(stderr, "[atp-rp-err] %s\n", (tag));                         \
      fflush(stderr);                                                      \
    }                                                                      \
  } while (0)

// Structural FNV hash of an encoded problem term, for the
// THVM_ATP_RECYCLE_DEBUG wire probe: two runs of the SAME WL problem
// must show the SAME hashes -- a drifting hash means the WL-side encode
// (not the engine) is what a poisoned session corrupts.
static u64 atp_rp_hash_term(Term t, u32 depth) {
  u64 h = 1469598103934665603ULL;
  h ^= (u64)term_tag(t); h *= 1099511628211ULL;
  if (term_tag(t) == TAG_CTR) {
    h ^= (u64)term_ext(t); h *= 1099511628211ULL;
    if (depth < 64u) {
      u32 n = term_ctr_n(t);
      h ^= (u64)n; h *= 1099511628211ULL;
      for (u32 i = 0; i < n; i++) {
        h ^= atp_rp_hash_term(term_ctr_at(t, i), depth + 1u);
        h *= 1099511628211ULL;
      }
    }
  } else {
    h ^= (u64)term_val(t); h *= 1099511628211ULL;
  }
  return h;
}

// === 8.7c: CTR-builder helper for the WL-side ATP encoder ========
//
// Builds a TAG_CTR Term whose children come from a list of
// pre-built Term integer values.  Returns the new Term's raw
// integer value.
//
// Inputs:
//   args[0] = label (mint).
//   args[1] = children MTensor (Integer rank-1); empty list for
//             nullary CTR.
//
// Output: mint = packed Term value.
//
// Uses MTensor (rather than NumericArray) for the children list
// because empty MTensor[] flows cleanly through LibraryLink type
// coercion.
EXTERN_C DLLEXPORT int thvm_wl_term_new_ctr(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)argc;
  mint label = MArgument_getInteger(args[0]);
  MTensor t  = MArgument_getMTensor(args[1]);
  mint n     = libData->MTensor_getFlattenedLength(t);
  const mint *data = libData->MTensor_getIntegerData(t);

  Term children[REWRITE_MAX_ARITY];
  if ((u32)n > REWRITE_MAX_ARITY) return LIBRARY_FUNCTION_ERROR;
  for (mint i = 0; i < n; i++) children[i] = (Term)data[i];

  Term out = term_new_ctr((u32)label, children, (u32)n);
  MArgument_setInteger(res, (mint)out);
  return LIBRARY_NO_ERROR;
}

// === 8.7b: ATP runner via LibraryLink ============================
//
// Inputs:
//   args[0] = MNumericArray (Int64) of packed Term values in the
//             ATP wire layout (see AtpWire below).
//   args[1] = max_steps  (mint)
//   args[2] = max_label  (mint; sizes the trivial precedence /
//             weights tables.  v0 uses a uniform config that
//             gives KBO_UN for most comparisons -- the saturator
//             falls into unfailing fallback.  Future stages can
//             pass a real precedence array.)
//
// Output: MNumericArray (Int64) `[status, n_rules, n_trace, n_cps]`.
//
// Designed for direct WL test usage with manually-built Terms
// (per the 8.7a memo's two-layer plan).  Stage 8.7c-d add the
// WL-side encoder + TATP[] surface.
#define ATP_WL_CFG_MAX_LABELS 4096

// === ATP wire layout =============================================
//
// The packed Int64 problem array every ATP runner takes as args[0]
// (the WL encoder atpEncodeProblem emits exactly this):
//
//   [n_goals, n_axioms,
//    lhs_0, rhs_0, ..., lhs_{n_axioms-1}, rhs_{n_axioms-1},
//    goal_lhs_0, goal_rhs_0, ..., goal_lhs_{n_goals-1}, goal_rhs_{n_goals-1},
//    flag_0, ..., flag_{n_axioms-1}]
//
// Length = 2 + 3*n_axioms + 2*n_goals.
//
// n_goals == 0 is completion mode (no goal -- the engine saturates
// until the CP queue empties or the step/wall budget is hit);
// n_goals == 1 the single-conjecture case; n_goals > 1 a multi-goal
// conjunction (FindEquationalProof[{g1, g2}, axioms]) closed off one
// saturation via thvm_atp_set_goals.  n_goals caps at ATP_MAX_GOALS.
// flag_i: 0 = equation (engine orients via KBO), 1 = pre-oriented
// (use lhs -> rhs directly).
typedef struct {
  u32            n_goals;
  u32            n_ax;
  const int64_t *data;
} AtpWire;

// Validate the packed header + total length.  Returns 1 and fills *w
// on success, 0 on a malformed array.
static int atp_wire_parse(const int64_t *data, mint flat_len, AtpWire *w) {
  if (flat_len < 2) return 0;
  int64_t n_goals_i = data[0];
  int64_t n_ax_i    = data[1];
  if (n_goals_i < 0 || n_goals_i > (int64_t)ATP_MAX_GOALS) return 0;
  if (n_ax_i < 0) return 0;
  if ((int64_t)flat_len != 2 + 3 * n_ax_i + 2 * n_goals_i) return 0;
  w->n_goals = (u32)n_goals_i;
  w->n_ax    = (u32)n_ax_i;
  w->data    = data;
  return 1;
}

static Term atp_wire_ax_lhs(const AtpWire *w, u32 i) {
  return (Term)w->data[2 + 2 * i + 0];
}
static Term atp_wire_ax_rhs(const AtpWire *w, u32 i) {
  return (Term)w->data[2 + 2 * i + 1];
}
static int64_t atp_wire_ax_flag(const AtpWire *w, u32 i) {
  return w->data[2 + 2 * w->n_ax + 2 * w->n_goals + i];
}
static Term atp_wire_goal_lhs(const AtpWire *w, u32 g) {
  return (Term)w->data[2 + 2 * w->n_ax + 2 * g + 0];
}
static Term atp_wire_goal_rhs(const AtpWire *w, u32 g) {
  return (Term)w->data[2 + 2 * w->n_ax + 2 * g + 1];
}

// Record each constructor label's arity into `ar` (indexed by label,
// value = arity + 1; 0 = label unseen).  Used to find the minimal-precedence
// 0-arity signature constant for WM -auto FVI grounding parity.
static void wl_collect_arity(Term t, u32 *ar, u32 max_lab) {
  if (t == 0u || term_tag(t) != TAG_CTR) return;
  u32 lab = term_ext(t);
  u32 n   = term_ctr_n(t);
  if (lab <= max_lab) ar[lab] = n + 1u;
  for (u32 i = 0; i < n; i++) wl_collect_arity(term_ctr_at(t, i), ar, max_lab);
}

// Install the wire's goals on `atp`.  n_goals == 0 leaves the state in
// completion mode.  The single-goal case keeps the historical bridge
// semantics byte-identical: a (0, 0) pair is tolerated as "no goal"
// and thvm_atp_set_goal's return is not consulted.  Multi-goal routes
// through thvm_atp_set_goals; returns 0 only on its rejection.
static int atp_wire_install_goals(AtpState *atp, const AtpWire *w) {
  if (w->n_goals == 0u) return 1;
  if (w->n_goals == 1u) {
    Term gl = atp_wire_goal_lhs(w, 0);
    Term gr = atp_wire_goal_rhs(w, 0);
    if (gl != 0u || gr != 0u) thvm_atp_set_goal(atp, gl, gr);
    return 1;
  }
  Term gls[ATP_MAX_GOALS], grs[ATP_MAX_GOALS];
  for (u32 g = 0; g < w->n_goals; g++) {
    gls[g] = atp_wire_goal_lhs(w, g);
    grs[g] = atp_wire_goal_rhs(w, g);
  }
  return thvm_atp_set_goals(atp, gls, grs, w->n_goals) ? 1 : 0;
}

// Push the wire's axioms onto `atp`, dispatching on each flag between
// thvm_atp_add_equation (0) and thvm_atp_install_oriented_rule (1).
// Returns 0 when an equation add fails (the historical per-site error
// path); a duplicate pre-oriented install is benign.
static int atp_wire_install_axioms(AtpState *atp, const AtpWire *w) {
  for (u32 i = 0; i < w->n_ax; i++) {
    Term lhs = atp_wire_ax_lhs(w, i);
    Term rhs = atp_wire_ax_rhs(w, i);
    if (atp_wire_ax_flag(w, i) == 1) {
      (void)thvm_atp_install_oriented_rule(atp, lhs, rhs);
    } else if (!thvm_atp_add_equation(atp, lhs, rhs)) {
      return 0;
    }
  }
  return 1;
}
// === 8.9e: existential ATP runner ================================
//
// Mirrors thvm_wl_atp_run but takes an extra `witness_ids`
// MTensor (1-D Integer): the user-declared FVR ids whose
// bindings should be returned.  Output array grows by `n_witness`
// trailing Term values (raw Int64 packed Term form).
//
// Inputs:
//   args[0] = packed_terms NumericArray (Int64), same layout as
//             thvm_wl_atp_run.  Existential goals are single-
//             conjecture only: n_goals must be exactly 1.
//   args[1] = max_steps     (mint).
//   args[2] = max_label     (mint).
//   args[3] = witness_ids   MTensor (Integer rank-1).
//
// Output: Int64 NumericArray of length 4 + n_witness:
//   [status, n_rules, n_trace, n_cps,
//    witness_term_0, witness_term_1, ...].
EXTERN_C DLLEXPORT int thvm_wl_atp_run_existential(
    WolframLibraryData libData, mint argc,
    MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na  = MArgument_getMNumericArray(args[0]);
  mint max_steps    = MArgument_getInteger(args[1]);
  mint max_label    = MArgument_getInteger(args[2]);
  MTensor witness_t = MArgument_getMTensor(args[3]);

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);

  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire) || wire.n_goals != 1u) {
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 n_ax = wire.n_ax;

  mint n_witness         = libData->MTensor_getFlattenedLength(witness_t);
  const mint *witness_ids = libData->MTensor_getIntegerData(witness_t);

  if ((u32)max_label >= ATP_WL_CFG_MAX_LABELS) {
    return LIBRARY_FUNCTION_ERROR;
  }
  static u32 wl_weights2[ATP_WL_CFG_MAX_LABELS];
  static u32 wl_precedence2[ATP_WL_CFG_MAX_LABELS];
  for (u32 i = 0; i < (u32)max_label + 1; i++) {
    wl_weights2[i] = 1;
    wl_precedence2[i] = i + 1;
  }
#ifdef ATP_AUTO_PREC
  // Waldmeister-style auto-precedence: replace the syntactic
  // `i+1` precedence with one derived from per-operator algebraic-
  // property analysis of the axiom set (PhilMarlow /
  // Praezedenzgenerator port, src/atp/precedence.c).
  {
    static Term ax_lhs[ATP_WL_CFG_MAX_LABELS];
    static Term ax_rhs[ATP_WL_CFG_MAX_LABELS];
    u32 n_ax_use = n_ax < ATP_WL_CFG_MAX_LABELS ? n_ax
                                                : ATP_WL_CFG_MAX_LABELS;
    for (u32 i = 0; i < n_ax_use; i++) {
      ax_lhs[i] = atp_wire_ax_lhs(&wire, i);
      ax_rhs[i] = atp_wire_ax_rhs(&wire, i);
    }
    atp_auto_precedence(ax_lhs, ax_rhs, n_ax_use,
                        (u32)max_label + 1, wl_precedence2);
  }
#endif
  static KboConfig wl_kbo2;
  wl_kbo2.weights    = wl_weights2;
  wl_kbo2.precedence = wl_precedence2;
  wl_kbo2.n_labels   = (u32)max_label + 1;
  wl_kbo2.var_weight = 1;

  AtpState *atp = thvm_atp_init(&wl_kbo2, (u32)max_steps);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;

  if (!atp_wire_install_axioms(atp, &wire)) {
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
  Term goal_lhs = atp_wire_goal_lhs(&wire, 0);
  Term goal_rhs = atp_wire_goal_rhs(&wire, 0);
  if (!thvm_atp_set_goal_existential(atp, goal_lhs, goal_rhs)) {
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }

  AtpStatus st = thvm_atp_run(atp);

  // Pack stats + witness terms.
  mint dims[1] = {4 + n_witness};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *odata = (int64_t *)naf->MNumericArray_getData(out);
  odata[0] = (int64_t)st;
  odata[1] = (int64_t)atp->n_rules;
  odata[2] = (int64_t)atp->n_trace;
  odata[3] = (int64_t)atp->n_cps;
  for (mint i = 0; i < n_witness; i++) {
    Term wt = thvm_atp_get_witness(atp, (u32)witness_ids[i]);
    odata[4 + i] = (int64_t)wt;
  }

  thvm_atp_free(atp);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_atp_run(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint max_steps   = MArgument_getInteger(args[1]);
  mint max_label   = MArgument_getInteger(args[2]);

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);

  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire)) return LIBRARY_FUNCTION_ERROR;

  // Build a trivial KboConfig: uniform weight=1, precedence=label.
  // Most comparisons return KBO_UN, falling into unfailing fallback;
  // this is functionally correct but inefficient.  Future stages can
  // accept a real precedence + weights array.
  if ((u32)max_label >= ATP_WL_CFG_MAX_LABELS) {
    return LIBRARY_FUNCTION_ERROR;
  }
  static u32 wl_weights[ATP_WL_CFG_MAX_LABELS];
  static u32 wl_precedence[ATP_WL_CFG_MAX_LABELS];
  for (u32 i = 0; i < (u32)max_label + 1; i++) {
    wl_weights[i] = 1;
    wl_precedence[i] = i + 1;
  }
  static KboConfig wl_kbo;
  wl_kbo.weights    = wl_weights;
  wl_kbo.precedence = wl_precedence;
  wl_kbo.n_labels   = (u32)max_label + 1;
  wl_kbo.var_weight = 1;

  AtpState *atp = thvm_atp_init(&wl_kbo, (u32)max_steps);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;

  // Push axioms.  flag_i (tail block) dispatches between equation
  // (engine orients via KBO) and pre-oriented (lhs -> rhs directly).
  if (!atp_wire_install_axioms(atp, &wire)) {
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
  // Set the goal(s).  Completion mode (n_goals == 0, or a (0, 0)
  // single-goal pair) means "no goal" -- the engine then saturates the
  // axioms until the queue empties (a finite complete system) or the
  // step/wall budget is hit, and the caller reads the derived rule set
  // (MainRules) as the completion lemmas.  goal_check returns
  // ATP_RUNNING whenever no goal is set, so the run is bounded only by
  // MaxSteps / TimeConstraint.
  if (!atp_wire_install_goals(atp, &wire)) {
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }

  g_atp_abort_libData = libData;
  thvm_atp_abort_hook = atp_abort_cb;
  AtpStatus st = thvm_atp_run(atp);
  thvm_atp_abort_hook = NULL;
  g_atp_abort_libData = NULL;
  if (st == ATP_ABORTED) { thvm_atp_free(atp); return LIBRARY_FUNCTION_ERROR; }

  // Pack stats into a 4-element Int64 NumericArray.
  mint dims[1] = {4};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *odata = (int64_t *)naf->MNumericArray_getData(out);
  odata[0] = (int64_t)st;
  odata[1] = (int64_t)atp->n_rules;
  odata[2] = (int64_t)atp->n_trace;
  odata[3] = (int64_t)atp->n_cps;

  thvm_atp_free(atp);

  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// === ENIGMA Tier 1: push a trained CP-selection model ============
//
// Loads a runtime model used by ATP_CP_WEIGHT_LEARNED (CriticalPairWeight
// -> "Learned").  args[0] is a flat Real (f64) parameter vector in the
// thvm_atp_set_learned_scorer layout (kind, hidden, mean[14], inv_std[14],
// then LINEAR or MLP weights).  An EMPTY array clears the model and
// reverts to the baked-in logistic regression.  Returns 1 on success,
// 0 on a malformed blob (engine keeps the baked-in scorer).  Process-
// global: set once, used by every subsequent proof run.
EXTERN_C DLLEXPORT int thvm_wl_atp_set_learned_scorer(WolframLibraryData libData,
                                                      mint argc, MArgument *args,
                                                      MArgument res) {
  (void)argc;
  MTensor t = MArgument_getMTensor(args[0]);
  mint len  = libData->MTensor_getFlattenedLength(t);
  if (len == 0) {
    thvm_atp_clear_learned_scorer();
    MArgument_setInteger(res, 1);
    return LIBRARY_NO_ERROR;
  }
  const double *blob = libData->MTensor_getRealData(t);
  int ok = thvm_atp_set_learned_scorer(blob, (u32)len);
  MArgument_setInteger(res, ok);
  return LIBRARY_NO_ERROR;
}

// === ENIGMA Tier 2: push a trained GCN model ====================
//
// Loads the GNN used by the in-engine C re-rank (thvm_atp_gnn_rerank).
// args[0] is a flat Real (f64) parameter vector in the
// thvm_atp_set_gnn_scorer layout ([R, H], then per-round W1/Ws/Bh, then
// Wout/Bout).  An EMPTY array clears the model.  Returns 1 on success, 0
// on a malformed blob.  Process-global, set once and reused.  The GCN
// forward runs entirely on thvm's own tensor runtime in C, no WL in
// the per-step loop.
EXTERN_C DLLEXPORT int thvm_wl_atp_set_gnn_scorer(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  (void)argc;
  MTensor t = MArgument_getMTensor(args[0]);
  mint len  = libData->MTensor_getFlattenedLength(t);
  if (len == 0) {
    thvm_atp_clear_gnn_scorer();
    MArgument_setInteger(res, 1);
    return LIBRARY_NO_ERROR;
  }
  const double *blob = libData->MTensor_getRealData(t);
  int ok = thvm_atp_set_gnn_scorer(blob, (u32)len);
  MArgument_setInteger(res, ok);
  return LIBRARY_NO_ERROR;
}

// === ATP runner with proof extraction ============================
//
// Mirrors thvm_wl_atp_run, but on a goal closed by the single-NF
// check it also extracts the equational rewrite chain and ships
// TWO derivations to WL:
//
//   (1) The completion-saturated MAIN state's full DAG -- its rule
//       set R, the completion trace[] (which critical pairs birthed
//       which rules), the rule -> trace map, and the proof chain
//       extracted against R.  A hard goal (DoubleNegation) closes
//       only here, over completion-derived rules.
//
//   (2) A SEPARATE `ext` state whose rule set is the input axioms
//       oriented once -- no completion.  Its proof chain, when it
//       exists, is over the axioms themselves, so the WL side can
//       cite the axioms directly.  Axiom-confluent goals (transitiv-
//       ity, substitution) close here with a verifier-friendly
//       axiom-cited dataset.
//
// The WL consumer prefers the `ext` chain (simple axiom-cited
// dataset) and falls back to the main DAG only when `ext` cannot
// close the goal.
//
// Inputs: identical to thvm_wl_atp_run plus a wall-seconds arg
//   args[0] = packed_terms NumericArray (Int64).
//   args[1] = max_steps  (mint).
//   args[2] = max_label  (mint).
//   args[3] = wall_seconds (Real, 0.0 = unbounded).  The saturator
//             bails with ATP_TIMEOUT once the deadline passes -- the
//             only defense against recursively-defined axioms like
//             CombinatorAxioms' `Y x == x (Y x)` whose CP fan-out
//             is unbounded.
//   args[4] = cp_weight (Integer): AtpCpWeightMode, or -1 to keep
//             thvm_atp_init's default (ATP_CP_WEIGHT_GT).
//   args[5] = ordering  (Integer): 0 = KBO, 1 = LPO.
//   args[6] = auto_prec (Integer): 1 = Waldmeister auto-precedence
//             from axiom analysis, 0 = identity precedence.
//   args[7] = use_mnf (Integer): 1 = enable the MNF goal-directed
//             front search (Method -> "GoalDirected"), 0 = single-NF
//             completion only.  No effect unless the dylib was built
//             with -DATP_MNF (the paclet always is).
//
// Output: one self-describing Int64 NumericArray.
//   header (8 ints):
//     [0] status  [1] n_rules  [2] n_trace  [3] n_cps  [4] n_steps
//     [5] ext_n_rules  [6] ext_n_steps  [7] mnf_n_steps
//   then the MAIN-state blocks, sizes derived from the header:
//     rules    -- 2*n_rules ints: lhs_i, rhs_i (packed Terms)
//     r_trace  -- n_rules ints:   trace index that birthed rule i
//     trace    -- variable: per entry  reason, parent_a, parent_b,
//                 lhs, rhs, pos_len, pos[0..pos_len).  Non-CP
//                 entries have pos_len == 0; a TRACE_CP entry's
//                 pos is the superposition path (see atp_trace_push
//                 / atp_trace_push_cp).
//     steps    -- variable: per step  side, rule, fwd, pos_len,
//                 pos[0..pos_len), before, after (packed Terms).
//                 A multi-goal run tags side as 2*g + side (goal-major
//                 order, see atp_extract_goal_chains); n_goals <= 1
//                 keeps the historical 0/1 values.
//   then the EXT-state blocks:
//     ext_rules -- 2*ext_n_rules ints
//     ext_steps -- variable: per step  side, rule, fwd, pos_len,
//                  pos[0..pos_len), before, after.
//     mnf_steps -- variable: same per-step layout; the GREEN/RED
//                  front chains for a goal closed by the MNF search.
//   then the goal normal forms and the rule kinds:
//     n_nf, then lhs_0, rhs_0, lhs_1, ... -- each goal side normalized
//     under the final R and E (n_nf = 2*n_goals).
//     kinds    -- n_rules ints: 1 an oriented rule, 0 an unorientable
//                 equation (applied by ordered rewriting), -1 an empty
//                 or deleted slot.
//   WL walks the variable-width blocks with a cursor (pos_len
//   drives the stride).

// Per-goal proof extraction.  For a multi-goal conjunction, point the
// state's single-goal alias at each conjunct in turn and extract that
// conjunct's rewrite chain against the state's R (the saturation is
// SHARED; only the chain start differs per goal).  Each emitted step's
// `side` is tagged 2*g + side so the WL decoder can split the flat
// steps block back into per-goal chains; n_goals <= 1 keeps the
// historical 0/1 encoding (goal 0's tag is the identity).  A conjunct
// whose two sides never meet under single-NF rewriting (e.g. one
// closed by the MNF front search) contributes no steps; the WL side
// detects the gap (a non-reflexive conjunct with an empty chain) and
// falls back to the completion-lemma dataset.  Mutating the alias is
// safe post-run: goals_lhs/goals_rhs are GC roots, and the extraction
// reads only goal_lhs/goal_rhs.
static u32 atp_extract_goal_chains(AtpState *s, AtpProofStep *out, u32 cap) {
  if (s->n_goals <= 1u) return thvm_atp_proof_extract(s, out, cap);
  u32 n = 0;
  for (u32 g = 0; g < s->n_goals; g++) {
    s->goal_lhs = s->goals_lhs[g];
    s->goal_rhs = s->goals_rhs[g];
    u32 ng = thvm_atp_proof_extract(s, out + n, cap - n);
    for (u32 k = 0; k < ng; k++) out[n + k].side = 2u * g + out[n + k].side;
    n += ng;
  }
  return n;
}

// Capped TREE-size count (DAG unfolded), iterative.  Diagnostic only:
// reports how large a term would decode WL-side (decodeAtpTerm builds
// the unshared tree), without hanging on an exponential unfold --
// stops as soon as `cap` nodes have been counted.
static u32 wl_atp_tree_count_upto(Term t, u32 cap) {
  enum { WL_TCU_STACK = 4096 };
  static Term stk[WL_TCU_STACK];
  u32 sp = 0u, n = 0u;
  stk[sp++] = t;
  while (sp > 0u) {
    Term cur = stk[--sp];
    if (++n >= cap) return cap;
    if (term_tag(cur) != TAG_CTR) continue;
    u32 k = term_ctr_n(cur);
    for (u32 i = 0; i < k && sp < WL_TCU_STACK; i++) {
      stk[sp++] = term_ctr_at(cur, i);
    }
  }
  return n;
}

// The run in flight.  The heap-exhaustion handler frees it and collects,
// so a run that ran out of heap leaves neither its state nor its cells to
// the next call (which would otherwise exhaust the full heap at once).
static AtpState *g_rp_atp  = NULL;
static AtpState *g_rp_ext  = NULL;
static Term     *g_rp_wire = NULL;

static void atp_rp_release(void) {
  if (g_rp_ext != NULL) {
    thvm_atp_free(g_rp_ext);
    g_rp_ext = NULL;
  }
  if (g_rp_atp != NULL) {
    g_rp_atp->gc_extra_roots   = NULL;
    g_rp_atp->n_gc_extra_roots = 0u;
    thvm_atp_free(g_rp_atp);
    g_rp_atp = NULL;
  }
  free(g_rp_wire);
  g_rp_wire = NULL;
}

// === Kept completed systems (TAtpComplete) ===========================
//
// A run asked to keep its state (thvm_wl_atp_next_run) registers it here,
// under the id of a WL "AtpSystem" managed expression, instead of freeing
// it; the expression's collection frees it again (atp_sys_manager).  A kept
// system answers normal-form queries through the flatterm normalizer
// (thvm_atp_normal_form), which reads only the off-heap rule mirror, so
// later runs that collect the shared heap do not disturb it.  Its ordering
// is copied out of the run's static config arrays, which the next run
// overwrites.

#define ATP_SYS_MAX 256

typedef struct {
  mint      id;           // the managed expression's id; 0 = free slot
  AtpState *s;
  KboConfig kbo;
  LpoConfig lpo;
  u32      *weights;
  u32      *kbo_prec;
  u32      *lpo_prec;
} AtpSystem;

static AtpSystem g_sys[ATP_SYS_MAX];
static mint      g_next_keep      = 0;    // managed id the next run keeps under
static u64       g_next_max_alloc = 0u;   // allocation budget of the next run
static u32       g_next_push_threads = 0u;   // push-batch threads of the next run (0: default)

static AtpSystem *atp_sys_find(mint id) {
  if (id <= 0) return NULL;
  for (u32 i = 0; i < ATP_SYS_MAX; i++) {
    if (g_sys[i].id == id) return &g_sys[i];
  }
  return NULL;
}

static void atp_sys_release(AtpSystem *h) {
  if (h->s != NULL) thvm_atp_free(h->s);
  free(h->weights);
  free(h->kbo_prec);
  free(h->lpo_prec);
  memset(h, 0, sizeof *h);
}

// WL calls a manager with mode 0 when the managed expression is created
// and mode 1 when it is released.
static void atp_sys_manager(WolframLibraryData libData, mbool mode, mint id) {
  (void)libData;
  if (mode == 0) return;
  AtpSystem *h = atp_sys_find(id);
  if (h != NULL) atp_sys_release(h);
}

static u32 *atp_sys_copy_u32(const u32 *src, u32 n) {
  u32 *dst = (u32 *)malloc((size_t)(n > 0u ? n : 1u) * sizeof(u32));
  if (dst != NULL && n > 0u) memcpy(dst, src, (size_t)n * sizeof(u32));
  return dst;
}

// Keep `s` under managed id `id`.  Returns 1 on success; on failure the
// caller frees `s` as usual.  AC completion normalizes through the rules'
// heap Terms, which a later collection moves, so it is not kept.
static int atp_sys_keep(AtpState *s, mint id) {
  if (thvm_atp_get_ac_mask() != 0ull || s->kbo == NULL) return 0;
  AtpSystem *h = NULL;
  for (u32 i = 0; i < ATP_SYS_MAX; i++) {
    if (g_sys[i].id == 0) { h = &g_sys[i]; break; }
  }
  if (h == NULL) return 0;
  u32 n = s->kbo->n_labels;
  h->weights  = atp_sys_copy_u32(s->kbo->weights, n);
  h->kbo_prec = atp_sys_copy_u32(s->kbo->precedence, n);
  if (s->lpo != NULL) h->lpo_prec = atp_sys_copy_u32(s->lpo->precedence, s->lpo->n_labels);
  if (h->weights == NULL || h->kbo_prec == NULL || (s->lpo != NULL && h->lpo_prec == NULL)) {
    free(h->weights); free(h->kbo_prec); free(h->lpo_prec);
    memset(h, 0, sizeof *h);
    return 0;
  }
  h->kbo            = *s->kbo;
  h->kbo.weights    = h->weights;
  h->kbo.precedence = h->kbo_prec;
  s->kbo            = &h->kbo;
  if (s->lpo != NULL) {
    h->lpo            = *s->lpo;
    h->lpo.precedence = h->lpo_prec;
    s->lpo            = &h->lpo;
  }
  s->wall_deadline_us = 0u;
  s->gc_extra_roots   = NULL;
  s->n_gc_extra_roots = 0u;
  atp_ft_mirror_ensure(s);
  h->s  = s;
  h->id = id;
  return 1;
}

// Terms in prefix form, one Int64 array for a whole list: [n, t_1, ..., t_n]
// with a compound term written label (>= 1), arity, then its arguments, and
// variable k written -(k + 1).  These build and read a problem or a batch of
// queries in one call instead of one per node.
static int atp_prefix_build(const int64_t *d, mint n, mint *pos, Term *out, u32 depth) {
  if (*pos >= n || depth > 100000u) return 0;
  int64_t v = d[(*pos)++];
  if (v < 0) {
    *out = term_new_fvr((u32)(-v - 1));
    return 1;
  }
  if (v == 0 || *pos >= n) return 0;
  int64_t ar = d[(*pos)++];
  if (ar < 0 || ar > (int64_t)(n - *pos)) return 0;
  Term  small[8];
  Term *cs = ar <= 8 ? small : (Term *)malloc((size_t)ar * sizeof(Term));
  if (cs == NULL) return 0;
  int ok = 1;
  for (int64_t k = 0; k < ar && ok; k++) ok = atp_prefix_build(d, n, pos, &cs[k], depth + 1u);
  if (ok) *out = term_new_ctr((u32)v, cs, (u32)ar);
  if (cs != small) free(cs);
  return ok;
}

typedef struct { int64_t *d; mint n, cap; } AtpPrefixBuf;

static int atp_prefix_push(AtpPrefixBuf *b, int64_t v) {
  if (b->n == b->cap) {
    mint cap = b->cap ? 2 * b->cap : 256;
    int64_t *nd = (int64_t *)realloc(b->d, (size_t)cap * sizeof(int64_t));
    if (nd == NULL) return 0;
    b->d = nd;
    b->cap = cap;
  }
  b->d[b->n++] = v;
  return 1;
}

static int atp_prefix_write(AtpPrefixBuf *b, Term t, u32 depth) {
  if (depth > 100000u) return 0;
  switch (term_tag(t)) {
    case TAG_FVR:
      return atp_prefix_push(b, -(int64_t)term_ext(t) - 1);
    case TAG_CTR: {
      u32 ar = term_ctr_n(t);
      if (!atp_prefix_push(b, (int64_t)term_ext(t)) || !atp_prefix_push(b, (int64_t)ar)) return 0;
      for (u32 k = 0; k < ar; k++) {
        if (!atp_prefix_write(b, term_ctr_at(t, k), depth + 1u)) return 0;
      }
      return 1;
    }
    default:
      return 0;
  }
}

// args[0]: terms in prefix form; result: the heap Terms, one per term.
EXTERN_C DLLEXPORT int thvm_wl_atp_terms_from_prefix(WolframLibraryData libData,
                                                     mint argc, MArgument *args,
                                                     MArgument res) {
  (void)argc;
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) return LIBRARY_FUNCTION_ERROR;
  mint n = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *d = (const int64_t *)naf->MNumericArray_getData(na);
  if (n < 1 || d[0] < 0) return LIBRARY_FUNCTION_ERROR;
  mint count = (mint)d[0], pos = 1;
  mint dims[1] = {count};
  MNumericArray out;
  if (naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out) != 0) return LIBRARY_FUNCTION_ERROR;
  int64_t *o = (int64_t *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < count; i++) {
    Term t = 0;
    if (!atp_prefix_build(d, n, &pos, &t, 0u)) {
      naf->MNumericArray_free(out);
      return LIBRARY_FUNCTION_ERROR;
    }
    o[i] = (int64_t)t;
  }
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// args[0]: heap Terms; result: the terms in prefix form.
EXTERN_C DLLEXPORT int thvm_wl_atp_terms_to_prefix(WolframLibraryData libData,
                                                   mint argc, MArgument *args,
                                                   MArgument res) {
  (void)argc;
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) return LIBRARY_FUNCTION_ERROR;
  mint n = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *d = (const int64_t *)naf->MNumericArray_getData(na);
  AtpPrefixBuf b = {NULL, 0, 0};
  int ok = atp_prefix_push(&b, (int64_t)n);
  for (mint i = 0; i < n && ok; i++) ok = atp_prefix_write(&b, (Term)d[i], 0u);
  if (!ok) { free(b.d); return LIBRARY_FUNCTION_ERROR; }
  mint dims[1] = {b.n};
  MNumericArray out;
  if (naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out) != 0) { free(b.d); return LIBRARY_FUNCTION_ERROR; }
  memcpy(naf->MNumericArray_getData(out), b.d, (size_t)b.n * sizeof(int64_t));
  free(b.d);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// Configure the next thvm_wl_atp_run_proof call: args[0] the managed id to
// keep its completed state under (0 = free it as usual), args[1] an
// allocation budget in heap cells (0 = none), args[2] when given the
// push-batch threads (0 = the default; THVM_ATP_PUSH_THREADS still wins).
EXTERN_C DLLEXPORT int thvm_wl_atp_next_run(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)libData;
  g_next_keep      = MArgument_getInteger(args[0]);
  mint cells       = MArgument_getInteger(args[1]);
  g_next_max_alloc = cells > 0 ? (u64)cells : 0u;
  mint threads     = (argc > 2) ? MArgument_getInteger(args[2]) : 0;
  g_next_push_threads = threads > 0 ? (u32)threads : 0u;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Whether a system is kept under managed id args[0].
EXTERN_C DLLEXPORT int thvm_wl_atp_system_q(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)libData; (void)argc;
  MArgument_setInteger(res, atp_sys_find(MArgument_getInteger(args[0])) != NULL ? 1 : 0);
  return LIBRARY_NO_ERROR;
}

// Normal forms of the heap Terms in args[1] (Int64 NumericArray) under the
// system kept under managed id args[0], as an Int64 NumericArray of Terms.
// Under heap pressure the inputs are collected first (as roots), so a long
// series of queries does not fill the heap.
EXTERN_C DLLEXPORT int thvm_wl_atp_system_normalize(WolframLibraryData libData,
                                                    mint argc, MArgument *args,
                                                    MArgument res) {
  (void)argc;
  AtpSystem *h = atp_sys_find(MArgument_getInteger(args[0]));
  if (h == NULL) return LIBRARY_FUNCTION_ERROR;
  MNumericArray na = MArgument_getMNumericArray(args[1]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint n = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *in = (const int64_t *)naf->MNumericArray_getData(na);
  Term *terms = (Term *)malloc((size_t)(n > 0 ? n : 1) * sizeof(Term));
  if (terms == NULL) return LIBRARY_FUNCTION_ERROR;
  for (mint i = 0; i < n; i++) terms[i] = (Term)in[i];
  if (atp_heap_under_pressure()) gc_collect(terms, (u32)n);
  static jmp_buf jb;
  thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted   = 0;
  u64 ac = thvm_atp_get_ac_mask();
  if (setjmp(jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    thvm_atp_set_ac_mask(ac);
    free(terms);
    gc_collect(NULL, 0);
    return LIBRARY_FUNCTION_ERROR;
  }
  thvm_atp_set_ac_mask(0ull);
  for (mint i = 0; i < n; i++) terms[i] = thvm_atp_normal_form(h->s, terms[i]);
  thvm_atp_set_ac_mask(ac);
  thvm_heap_exhaust_jmp = NULL;
  mint dims[1] = {n};
  MNumericArray out;
  if (naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out) != 0) {
    free(terms);
    return LIBRARY_FUNCTION_ERROR;
  }
  int64_t *o = (int64_t *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < n; i++) o[i] = (int64_t)terms[i];
  free(terms);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_atp_run_proof(WolframLibraryData libData,
                                             mint argc, MArgument *args,
                                             MArgument res) {
  (void)argc;
  // Heap-exhaust recovery: when thvm's bump allocator runs out of cells
  // (a diverging saturation on a hard NotableTheorem), instead of
  // exit(1) -- which orphans WolframKernel and ghost-kernels accumulate
  // until the OS panics -- longjmp back here and return
  // LIBRARY_FUNCTION_ERROR.  WL handles that as $Failed and the kernel
  // keeps running cleanly.  See feedback_wolframscript_oom_risk.md.
  //
  // Static-storage jmp_buf so a setjmp/longjmp pair survives early
  // returns from this entry: thvm_heap_exhaust_jmp can't safely point
  // at a stack-local jmp_buf because the many `return
  // LIBRARY_FUNCTION_ERROR` paths below leave it dangling between
  // calls.  A static buffer lives across calls; we just overwrite it
  // on each entry's setjmp.  Not thread-safe, which is fine -- thvm
  // is single-threaded inside a LibraryLink entry.
  mint next_keep      = g_next_keep;
  u64  next_max_alloc = g_next_max_alloc;
  g_next_keep      = 0;
  g_next_max_alloc = 0u;
  // every run sets its own push-batch thread request, so a configured run
  // never carries over to the next
  thvm_atp_set_push_threads(g_next_push_threads);
  g_next_push_threads = 0u;
  static jmp_buf jb;
  thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted   = 0;
  if (setjmp(jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    atp_rp_release();
    gc_collect(NULL, 0);
    fprintf(stderr, "thvm_wl_atp_run_proof: heap exhausted -- returning "
                    "LIBRARY_FUNCTION_ERROR (kernel preserved)\n");
    return LIBRARY_FUNCTION_ERROR;
  }
  // GC-state probe (THVM_ATP_RECYCLE_DEBUG): confirm the cross-run
  // semi-space state a following run inherits.  from_upper=1 means an
  // odd number of Cheney collects have swapped the active from-space
  // into the UPPER half (the canonical layout has from_start=0).  A
  // divergent post-Automatic run is expected to enter here with
  // from_upper=1.
  { static int dbg = -1; if (dbg < 0) dbg = getenv("THVM_ATP_RECYCLE_DEBUG") ? 1 : 0;
  if (dbg) {
    u64 fs = gc_enabled() ? gc_from_start() : 0;
    fprintf(stderr,
            "[atp-gcstate] enter run_proof: gc_enabled=%d gc_count=%llu "
            "from_start=%llu HEAP_NEXT=%llu from_upper=%d abortq=%d "
            "rss=%lldMB\n",
            gc_enabled(), (unsigned long long)gc_count(),
            (unsigned long long)fs, (unsigned long long)HEAP_NEXT,
            (gc_enabled() && fs != 0) ? 1 : 0, libData->AbortQ(),
            thvm_atp_live_rss_bytes() >> 20);
    fflush(stderr);
  } }
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint max_steps   = MArgument_getInteger(args[1]);
  mint max_label   = MArgument_getInteger(args[2]);
  double wall_seconds = MArgument_getReal(args[3]);
  // Method knobs (see TFindEquationalProof's Method option):
  //   args[4] cp_weight : -1 = leave thvm_atp_init's default
  //                       (ATP_CP_WEIGHT_GT), else an AtpCpWeightMode.
  //   args[5] ordering  : 0 = KBO (default), 1 = LPO.
  //   args[6] auto_prec : 0 = identity precedence, 1 = Waldmeister-
  //                       style auto-precedence from axiom analysis.
  //   args[17] precedence : explicit per-label precedence (Int64, 1).
  //                       Length 0 = inactive (use identity / auto_prec).
  //                       When non-empty, prec[label] gives the LPO/KBO
  //                       precedence rank of that label (higher = greater),
  //                       overriding both identity and auto_prec.  This is
  //                       the Method "Precedence"/"SkolemHighest" suboption,
  //                       mirroring Waldmeister's `p > q > nand` ORDERING.
  mint cp_weight = MArgument_getInteger(args[4]);
  mint ordering  = MArgument_getInteger(args[5]);
  mint auto_prec = MArgument_getInteger(args[6]);
  mint use_mnf   = MArgument_getInteger(args[7]);
  mint max_cp_w  = MArgument_getInteger(args[8]);   // Waldmeister MaxWeight (0 = unbounded)
  mint goal_intl = MArgument_getInteger(args[9]);   // goal-interleave ratio (0 = off)
  mint gnd_join  = MArgument_getInteger(args[10]);  // ground-joinability deletion (0 = off)
  mint sel_ratio = MArgument_getInteger(args[11]);  // CPdimension FIFO ratio (0 = default 11)

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    ATP_RP_ERR("wire-not-bit64");
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);

  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire)) {
    ATP_RP_ERR("wire-parse");
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 n_ax = wire.n_ax;

  if ((u32)max_label >= ATP_WL_CFG_MAX_LABELS) {
    ATP_RP_ERR("max-label");
    return LIBRARY_FUNCTION_ERROR;
  }
  static u32 wl_weights_p[ATP_WL_CFG_MAX_LABELS];
  static u32 wl_precedence_p[ATP_WL_CFG_MAX_LABELS];
  // Identity precedence: byte-identical to the pre-FVI default
  // (`wl_precedence_p[i] = i + 1`).  Reserved labels 1 and 2 happen
  // to land at ranks 2 and 3 here -- below all user labels (3..N) at
  // ranks 4..N+1.  The FVI hook in `thvm_atp_orient_and_add` only
  // needs the grounded LHS-vs-min_const compare to return KBO_GT,
  // which is satisfied as long as `min_const` sits BELOW the LHS
  // symbols (it does here, since user labels start at 3).
  for (u32 i = 0; i < (u32)max_label + 1; i++) {
    wl_weights_p[i]    = 1;
    wl_precedence_p[i] = i + 1;
  }
  // Waldmeister-style auto-precedence from axiom-set analysis, gated
  // at runtime by the Method "AutoPrecedence" suboption (was a
  // compile-time -DATP_AUTO_PREC switch).
  // auto_prec dispatch:
  //   0 = off (identity precedence, the default initialized above)
  //   1 = Waldmeister structural (atp_auto_precedence)
  //   2 = E/Vampire `sp=frequency` (atp_occurrence_precedence) --
  //       rare > common.  Historical name "Occurrence" kept.
  //   3 = Vampire `sp=reverse_frequency`
  //       (atp_reverse_frequency_precedence) -- common > rare.  Most
  //       common winning shape in tools/baselines/vampire_raw/ (122 wins).
  if (auto_prec != 0) {
    static Term ax_lhs[ATP_WL_CFG_MAX_LABELS];
    static Term ax_rhs[ATP_WL_CFG_MAX_LABELS];
    u32 n_ax_use = n_ax < ATP_WL_CFG_MAX_LABELS ? n_ax
                                                : ATP_WL_CFG_MAX_LABELS;
    for (u32 i = 0; i < n_ax_use; i++) {
      ax_lhs[i] = atp_wire_ax_lhs(&wire, i);
      ax_rhs[i] = atp_wire_ax_rhs(&wire, i);
    }
    // The frequency schemes count the goals too, as E's InvFreqRank and
    // Vampire's sp= count the conjecture (the CLI's
    // atp_frequency_precedence_g): a goal constant then has a rank of
    // its own rather than the unseen band.
    if (auto_prec == 2 || auto_prec == 3) {
      for (u32 g = 0; g < wire.n_goals && n_ax_use < ATP_WL_CFG_MAX_LABELS; g++) {
        ax_lhs[n_ax_use] = atp_wire_goal_lhs(&wire, g);
        ax_rhs[n_ax_use] = atp_wire_goal_rhs(&wire, g);
        n_ax_use++;
      }
    }
    if (auto_prec == 3) {
      atp_reverse_frequency_precedence(ax_lhs, ax_rhs, n_ax_use,
                                       (u32)max_label + 1, wl_precedence_p);
    } else if (auto_prec == 2) {
      atp_occurrence_precedence(ax_lhs, ax_rhs, n_ax_use,
                                (u32)max_label + 1, wl_precedence_p);
    } else {
      atp_auto_precedence(ax_lhs, ax_rhs, n_ax_use,
                          (u32)max_label + 1, wl_precedence_p);
    }
  }
  // Method "Precedence"/"SkolemHighest": an explicit per-label precedence
  // array overrides identity / auto_prec.  args[17] is a label-indexed
  // Int64 NumericArray; a 0-length array leaves the chosen default in
  // place, so the engine is byte-identical unless precedence is supplied.
  {
    MTensor prec_t = MArgument_getMTensor(args[17]);
    if (prec_t != NULL) {
      mint prec_len = libData->MTensor_getFlattenedLength(prec_t);
      if (prec_len > 0) {
        const mint *prec_data = libData->MTensor_getIntegerData(prec_t);
        u32 n_copy = (u32)prec_len <= (u32)max_label + 1 ? (u32)prec_len
                                                         : (u32)max_label + 1;
        for (u32 i = 0; i < n_copy; i++) {
          wl_precedence_p[i] = (u32)prec_data[i];
        }
      }
    }
  }
  // Method "FlattenGoal" fresh-constant precedence BAND (port of
  // pr_flatten_goal in tests/atp/test_atp_wolfram_bench.c, the CLI's
  // --flatten-goal / Twee --flatten-goal / Vampire naming transform).
  // The WL problem builder (atpFlattenGoalTransform in ATP.wl) appended
  // `fresh == subterm` definitional axioms naming the goal's compound
  // subterms; args[65] lists the fresh constants' labels in inner-first
  // collection order.  Open a strictly-minimal precedence band for
  // them: shift every OTHER label's precedence up by nsub, then hand
  // the fresh constants DISTINCT ranks 1..nsub (inner subterms lowest)
  // so they stay below every original symbol yet remain mutually
  // comparable (twee's funOccs key has no precedence ties -- equal
  // fresh precedences would leave fresh<->fresh equations KBO-
  // incomparable and drown the completion in unorientable pairs).  KBO
  // weight stays the uniform 1, so each definition orients
  // subterm -> fresh by weight alone.  A 0-length list leaves the
  // chosen precedence untouched (engine byte-identical).  Applied
  // after identity / auto_prec / explicit "Precedence" so the band
  // shifts whichever ordering is in effect, mirroring the CLI's shift
  // of the .pr header precedence.
  {
    MTensor fl_t = MArgument_getMTensor(args[65]);
    if (fl_t != NULL) {
      mint fl_len = libData->MTensor_getFlattenedLength(fl_t);
      if (fl_len > 0) {
        const mint *fl = libData->MTensor_getIntegerData(fl_t);
        static u8 fl_is_fresh[ATP_WL_CFG_MAX_LABELS];
        memset(fl_is_fresh, 0, (size_t)max_label + 1);
        for (mint j = 0; j < fl_len; j++) {
          if (fl[j] >= 0 && fl[j] <= max_label) fl_is_fresh[fl[j]] = 1u;
        }
        for (u32 l = 0; l <= (u32)max_label; l++) {
          if (!fl_is_fresh[l]) wl_precedence_p[l] += (u32)fl_len;
        }
        for (mint j = 0; j < fl_len; j++) {
          if (fl[j] >= 0 && fl[j] <= max_label) {
            wl_precedence_p[fl[j]] = 1u + (u32)j;
          }
        }
      }
    }
  }
  // Method "SymbolWeights": an explicit per-label KBO weight array
  // overrides the uniform-1 default initialized above.  Waldmeister
  // SymbolGewichte port (CLAS/SymbolGewichte.c::SG_SymbGewichteEintragen).
  // args[24] is a label-indexed Int64 NumericArray; a 0-length array
  // leaves all entries at 1 (engine byte-identical default).
  {
    MTensor sw_t = MArgument_getMTensor(args[24]);
    if (sw_t != NULL) {
      mint sw_len = libData->MTensor_getFlattenedLength(sw_t);
      if (sw_len > 0) {
        const mint *sw_data = libData->MTensor_getIntegerData(sw_t);
        u32 n_copy = (u32)sw_len <= (u32)max_label + 1 ? (u32)sw_len
                                                       : (u32)max_label + 1;
        for (u32 i = 0; i < n_copy; i++) {
          // A negative entry leaves the label at the default weight 1,
          // so the WL side passes a full label-length array; 0 is a real
          // weight (KBO admits it for the greatest unary symbol).
          if (sw_data[i] >= 0) {
            wl_weights_p[i] = (u32)sw_data[i];
          }
        }
      }
    }
  }
  // Method "KboWeightScheme" -> "InvPrecedence": derive per-symbol KBO
  // weights from the just-computed precedence (rank N..1).  Common
  // symbols (high precedence) get LOW weight; rare (low precedence)
  // get HIGH weight.  Mirrors Vampire `kws=inv_precedence`.  Skipped
  // when explicit "SymbolWeights" is supplied (the explicit array
  // wins per Vampire convention) or when no precedence is in play
  // (kws is a tweak on TOP of an ordering; without a precedence
  // gradient it would be uniform-1 anyway).  args[28].
  mint kws_mode = MArgument_getInteger(args[28]);
  if (kws_mode == 1) {
    MTensor sw_t_check = MArgument_getMTensor(args[24]);
    int sw_provided = 0;
    if (sw_t_check != NULL) {
      mint sw_len_c = libData->MTensor_getFlattenedLength(sw_t_check);
      sw_provided = (sw_len_c > 0);
    }
    if (!sw_provided) {
      // Find the max precedence rank actually assigned.  Any unseen
      // label has prec=0 (which stays weight 1 -- the uniform default).
      u32 max_p = 0u;
      for (u32 i = 0; i < (u32)max_label + 1; i++) {
        if (wl_precedence_p[i] > max_p) max_p = wl_precedence_p[i];
      }
      // weight[lab] = max_p - prec[lab] + 1 for seen labels; 1 for unseen.
      for (u32 i = 0; i < (u32)max_label + 1; i++) {
        if (wl_precedence_p[i] > 0u) {
          wl_weights_p[i] = max_p - wl_precedence_p[i] + 1u;
        }
      }
    }
  }
  // Method "LazyNormalize" -> True: DISCOUNT-style deferred CP
  // normalization (queue UN-normalized CPs, defer normalize to
  // selection time).  Engine lever in src/atp/_.c:7012; gated at the
  // saturation loop's lazy push site near line 11238.  args[29].
  mint lazy_norm_mode = MArgument_getInteger(args[29]);
  // Method "VarWeight" -> n: per-variable KBO weight override (default
  // 1).  Mirrors Waldmeister `-w VAR=N`.  args[25].  Pass <= 0 (or
  // omit) to keep the default 1.
  mint var_weight_in = MArgument_getInteger(args[25]);
  static KboConfig wl_kbo_p;
  wl_kbo_p.weights    = wl_weights_p;
  wl_kbo_p.precedence = wl_precedence_p;
  wl_kbo_p.n_labels   = (u32)max_label + 1;
  wl_kbo_p.var_weight = var_weight_in > 0 ? (u32)var_weight_in : 1u;

  AtpState *atp = thvm_atp_init(&wl_kbo_p, (u32)max_steps);
  g_rp_atp = atp;
  if (atp == NULL) { ATP_RP_ERR("atp-init"); return LIBRARY_FUNCTION_ERROR; }
  if (next_max_alloc != 0u) thvm_atp_set_max_alloc(atp, next_max_alloc);
  // LPO ordering: drives orientation purely by symbol precedence
  // (same precedence array as KBO).  Attached after init so it
  // overrides the KBO config in thvm_atp_orient_and_add / compare.
  static LpoConfig wl_lpo_p;
  if (ordering == 1) {
    wl_lpo_p.precedence = wl_precedence_p;
    wl_lpo_p.n_labels   = (u32)max_label + 1;
    thvm_atp_set_lpo(atp, &wl_lpo_p);
  }
  // CP-selection weight heuristic (Waldmeister's ClasHeuristics).
  if (cp_weight >= 0) {
    thvm_atp_set_cp_weight_mode(atp, (u32)cp_weight);
  }
  // ENIGMA "coop" interleave (Method "CoopWeight" / "CoopRatio"): every
  // coop_modulo-th selection picks by the secondary weight coop_mode (an
  // AtpCpWeightMode int, e.g. 3 = GT) instead of the primary.  Pairing the
  // learned primary scorer (cp_weight = 9 LEARNED) with a hand-tuned GT
  // secondary mirrors real ENIGMA, which selects cooperatively with the
  // base heuristic rather than by the model alone.  args[30]/[31] are the
  // suboptions; when off (modulo <= 0) fall back to the THVM_ATP_W2_*
  // env vars.  Both off -> the positional-arg path is byte-identical.
  {
    mint coop_mode   = MArgument_getInteger(args[30]);
    mint coop_modulo = MArgument_getInteger(args[31]);
    if (coop_modulo <= 0) {
      const char *w2m = getenv("THVM_ATP_W2_MODE");
      const char *w2k = getenv("THVM_ATP_W2_MODULO");
      if (w2m != NULL && w2k != NULL) {
        coop_mode   = atoi(w2m);
        coop_modulo = atoi(w2k);
      }
    }
    if (coop_mode >= 0 && coop_modulo > 0) {
      thvm_atp_set_w2(atp, (u32)coop_modulo, (u8)coop_mode);
    }
  }
  // Method -> {... "FreeVarInstance" -> True}: Waldmeister
  // RechtsUnfreiErzeugen (FVI) -- when an unorientable equation is
  // added to R, also push a grounded sibling rule substituting
  // ATP_RESERVED_LABEL_MIN_CONST for every free RHS variable absent
  // from the LHS.  Unblocks ExcludedMiddle / Noncontradiction /
  // EqualityOfInverses under Method->"Waldmeister".  args[32];
  // 0 = off (default, engine byte-identical).
  mint use_fvi = MArgument_getInteger(args[32]);
  thvm_atp_set_use_fvi(atp, (u8)(use_fvi != 0));
  // args[33]: Method -> {... "UseImplicitCp" -> True}, the trace-backed
  // deferred critical-pair lane (see atpImplicitCpOpt).
  mint use_implicit_cp = MArgument_getInteger(args[33]);
  thvm_atp_set_use_implicit_cp(atp, (u8)(use_implicit_cp != 0));
  // Method -> {... "DemoteOnLhsSimplify" -> True}: Waldmeister-faithful
  // IR-victim demotion (KPV_IROpferBehandeln / IR_PufferAuslesen).  A
  // rule that interreduction demotes re-queues its ORIGINAL sides only
  // after the new fact's CPs are generated (late FIFO age), with the
  // KPBehandelt `-kg r` treatment: size-gated oriented-rules-only
  // renormalize + joined-victim discard.  args[34]; 0 = off (default,
  // engine byte-identical -- victims re-queue immediately with the
  // slice-reduced pair).
  mint use_wm_demote = MArgument_getInteger(args[34]);
  thvm_atp_set_use_wm_demote(atp, (u8)(use_wm_demote != 0));
  // Method -> {... "OrphanMurder" -> True}: Waldmeister's orphan layout
  // (-ocrit, default ON in WM; KPVerwaltung.c:535 selectNonOrphan + the
  // per-rule lebtNoch bit).  1 selects WM's layout: a CP whose parent
  // rule was interreduced away is discarded lazily at pop time, and the
  // eager interreduce-time queue sweep -- a thvm extra WM does not have,
  // which changes live-queue composition -- is gated OFF.  args[35];
  // 0 = legacy layout (eager sweep ON, lazy discard OFF), engine
  // byte-identical.
  mint orphan_wm = MArgument_getInteger(args[35]);
  thvm_atp_set_use_orphan_murder(atp, (u8)(orphan_wm != 0));
  thvm_atp_set_use_eager_orphan_sweep(atp, (u8)(orphan_wm == 0));
  // Method -> {... "PopSubsume" -> True}: Waldmeister's -ks "s" stage
  // (KPV_Select, INF/KPVerwaltung.c:667) -- a popped CP whose
  // normalized pair is UNORIENTABLE and subsumed by an existing
  // unorientable equation (SS_TermpaarSubsummiertVonGM, both
  // orientations, one substitution over both sides, context-stripping
  // descent) is dropped before orientation.  args[36]; 0 = off
  // (default, engine byte-identical).
  mint pop_subsume = MArgument_getInteger(args[36]);
  thvm_atp_set_use_pop_subsume(atp, (u8)(pop_subsume != 0));
  // Method -> {... "ESetSubsume" -> True}: WM E-set subsumption
  // destroy on new-equation entry (GMSubsummierenMitGleichung,
  // INF/Interreduktion.c:251-274) -- a new unorientable equation
  // soft-deletes every existing E-member it subsumes, with no requeue
  // and no CP made.  args[37]; 0 = off (default, engine
  // byte-identical).
  mint eset_subsume = MArgument_getInteger(args[37]);
  thvm_atp_set_use_eset_subsume(atp, (u8)(eset_subsume != 0));
  // Method -> {... "BackwardGroundJoin" -> True}: WM backward
  // ground-joinability sterilization (-gj,
  // RueckwaertsGrundzusammenfuehrbarkeit, INF/Hauptkomponenten.c:
  // 260-306) -- after each new fact, existing facts that became
  // ground-joinable are sterilized (kept for rewriting, excluded from
  // CP formation, queued CPs orphaned).  args[38]; 0 = off (default,
  // matching WM's -gj CLI default, RUN/Parameter.c:317 -- NOT in the
  // Waldmeister presets).
  mint bwd_gj = MArgument_getInteger(args[38]);
  thvm_atp_set_use_bwd_ground_join(atp, (u8)(bwd_gj != 0));
  // Method -> {... "QueueSubsume" -> False}: push-time queue-vs-queue
  // subsumption gate.  thvm-native filter with NO WM counterpart
  // (recentCPinsert queues every treated survivor; each insert
  // consumes a w2 = ++CPNr FIFO age), so the "Waldmeister"* presets
  // pass 0 for WM-exact queue composition.  args[39]; nonzero = on
  // (the historical thvm engine default).
  mint queue_subsume = MArgument_getInteger(args[39]);
  thvm_atp_set_use_queue_subsume(atp, (u8)(queue_subsume != 0));
  // Method -> {... "EmissionOrder" -> True}: Waldmeister CP-emission
  // ORDER (src/atp/wm_order.c): each new fact's CP batch is sorted
  // into WM's emission order before pushing, so equal-weight CPs
  // receive their FIFO ages (w2) in WM's order
  // (U1_KPsBildenZuFaktum phase walk + DSBaum leaf-list order).
  // args[40]; 0 = off (default, engine byte-identical).
  mint wm_emission = MArgument_getInteger(args[40]);
  thvm_atp_set_use_emission_order(atp, (u8)(wm_emission != 0));
  // WM -auto minimal-constant FVI grounding (parity with the .pr bench,
  // test_atp_wolfram_bench.c:1173, and WM's SO_minimaleKonstante
  // re-resolution): under the -auto/Waldmeister preset (EmissionOrder on),
  // ground free-variable instances with the problem's own minimal-precedence
  // 0-arity SIGNATURE constant, NOT the reserved default (const2 analog).
  // Scan the axiom+goal signature for 0-arity user constructors (labels >= 3;
  // labels 1/2 are the engine's reserved FVI constants) and pick the smallest
  // precedence.  If the problem has no 0-arity signature constant the setter
  // is never called, so the reserved default stands (engine byte-identical).
  // Env kill switch THVM_WL_MINCONST=0 restores the reserved default.
  if (wm_emission != 0) {
    static int wl_mc = -1;
    if (wl_mc < 0) {
      const char *e = getenv("THVM_WL_MINCONST");
      wl_mc = (e != NULL && e[0] == '0') ? 0 : 1;
    }
    if (wl_mc) {
      static u32 wl_arity[ATP_WL_CFG_MAX_LABELS];
      for (u32 i = 0; i <= (u32)max_label; i++) wl_arity[i] = 0u;
      for (u32 i = 0; i < n_ax; i++) {
        wl_collect_arity(atp_wire_ax_lhs(&wire, i), wl_arity, (u32)max_label);
        wl_collect_arity(atp_wire_ax_rhs(&wire, i), wl_arity, (u32)max_label);
      }
      for (u32 g = 0; g < wire.n_goals; g++) {
        wl_collect_arity(atp_wire_goal_lhs(&wire, g), wl_arity, (u32)max_label);
        wl_collect_arity(atp_wire_goal_rhs(&wire, g), wl_arity, (u32)max_label);
      }
      u32 mc = 0u, n0 = 0u;
      for (u32 lab = 3u; lab <= (u32)max_label; lab++) {
        if (wl_arity[lab] != 1u) continue;   // arity+1==1 -> 0-arity constant
        n0++;
        if (mc == 0u || wl_precedence_p[lab] < wl_precedence_p[mc]) mc = lab;
      }
      if (getenv("THVM_WL_MINCONST_DBG"))
        fprintf(stderr, "WLMINCONST mc=%u prec=%u n0=%u max_label=%ld\n",
                mc, mc ? wl_precedence_p[mc] : 0u, n0, (long)max_label);
      if (mc != 0u) thvm_atp_set_min_const_label(atp, mc);
    }
  }
  // Overlap-exhausted-equation gate: OFF.  The pre-single-walk heuristic
  // (once advanced Sheffer OrAssoc firstdiv 14->19) is fully superseded by
  // the WM-faithful formation mechanisms AND it SUPPRESSES a real WM
  // overlap: on HillmanAxioms ImpliesSheffer c3 the derived commutativity
  // must overlap equation fact 3 at its activation (WM parents E6 x E2,
  // kept CP pops at fact 441); with the gate on, that CP never forms and
  // the equation arrives 14 selections late with swapped sides.  The full
  // golden battery is byte-identical without the gate (bench flip
  // committed alongside; THVM_ATP_OVERLAP_EXHAUST=1 re-arms in the bench
  // for archaeology).
  thvm_atp_set_use_overlap_exhaust(atp, 0u);
  // Method -> {... "IntakeOrder" -> True}: Waldmeister loader-level
  // axiom canonicalization + intake semantics (src/atp/wm_intake.c):
  // the first step permutes the queued axiom set into WM's canonical
  // sort order (SpezNormierung, WASIC/SpezNormierung.c:758-791) and
  // stamps it ultimate (initial=ultimate w1 = MIN_INT, w2 FIFO in
  // sorted order -- CLAS/NewClassification.c:315-330), so axioms pop
  // before any derived CP, in WM's order.  args[41]; 0 = off
  // (default, engine byte-identical).
  mint wm_intake = MArgument_getInteger(args[41]);
  thvm_atp_set_use_intake_order(atp, (u8)(wm_intake != 0));
  // Method -> {... "MixmostNF" -> True}: Waldmeister normal-form
  // STRATEGY `-nf mixmost` (the CLI default, RUN/Parameter.c:418-419;
  // NF/NFBildung.c:349-377) + the Regelbaum within-position retrieval
  // order (MO_RegelGefunden, INF/MatchOperationen.c:565-651): local
  // fixpoint at the reduced position + ancestor ascent instead of a
  // rescan from the root, exact-symbol-first rule choice when several
  // patterns match one position.  On non-confluent mid-completion R
  // this decides generation-time CP join verdicts (the duplicate-CP
  // multiplicity alignment class).  args[42]; 0 = off (default,
  // engine byte-identical).
  mint wm_mixmost = MArgument_getInteger(args[42]);
  thvm_atp_set_use_mixmost_nf(atp, (u8)(wm_mixmost != 0));
  if (getenv("THVM_ATP_GOAL_NF_DEBUG")) {
    fprintf(stderr, "[run_proof] entry: mixmost_arg=%lld record_norm_arg=%lld n_goals=%d\n",
            (long long)wm_mixmost, (long long)MArgument_getInteger(args[18]),
            (int)atp->n_goals);
  }
  // === Waldmeister CP-generation filter knobs (KPFilterErgaenzen,
  // INF/Unifikation1.c:1947-2014).  All default OFF (the unconfigured .pr
  // Orkus run), so the engine + the "Waldmeister"* presets stay byte-
  // identical with these off. ===
  // Method -> {... "Einsstern" -> True}: WM -einsstern CP filter
  // (EinsSternUeberlappung, Unifikation1.c:1039-1055) -- keep only CPs
  // whose overlap position is on the "1*" leftmost-argument spine.
  // args[43]; 0 = off (default).  Live CP-gen gate.
  mint einsstern = MArgument_getInteger(args[43]);
  thvm_atp_set_use_einsstern(atp, (u8)(einsstern != 0));
  // Method -> {... "NoOverlapBelowSkolem" -> True}: WM -nusfu CP filter
  // (NusfUeberlappung, Unifikation1.c:1082-1090) -- skip overlap
  // positions inside a skolem-function subterm.  args[44]; 0 = off
  // (default).  Inert on ground goals (no skolem symbols registered).
  mint nusfu = MArgument_getInteger(args[44]);
  thvm_atp_set_use_no_overlap_below_skolem(atp, (u8)(nusfu != 0));
  // Method -> {... "Reclassify" -> True}: WM -reclas CP reweight during
  // the CP-set IR sweep (C_ReClassify, CLAS/NewClassification.c:398-430).
  // args[45]; 0 = off (default).  Inert unless CPSetInterreduce is also
  // enabled; distinct from DemoteOnLhsSimplify.
  mint reclassify = MArgument_getInteger(args[45]);
  thvm_atp_set_use_reclassify(atp, (u8)(reclassify != 0));
  // Method -> {... "ReversedCompletion" -> True}: WM -kern head-stand
  // completion (KernUeberlappung, Unifikation1.c:1243-1268).  args[46];
  // 0 = off (default).  Vacuous on the ground-goal surface (combinator/
  // existential lane).
  mint reversed = MArgument_getInteger(args[46]);
  thvm_atp_set_use_reversed_completion(atp, (u8)(reversed != 0));
  // Method -> {... "SUEManagement" -> True}: WM -sue SUE-management
  // statistics module selector (RUN/Parameter.c:138-145).  args[47];
  // 0 = off (default).  Pure statistics selector, no trajectory effect.
  mint sue = MArgument_getInteger(args[47]);
  thvm_atp_set_use_sue_management(atp, (u8)(sue != 0));
  // Method -> {... "CriticalGoalInterreduce" -> True}: WM -cg CG-set
  // interreduction (KPV_CGMengeInterreduzieren, KPVerwaltung.c:835-849).
  // args[48]; 0 = off (default).  Inert on ground goals (CG heap empty).
  mint cg_ir = MArgument_getInteger(args[48]);
  thvm_atp_set_use_critical_goal_interreduce(atp, (u8)(cg_ir != 0));
  // Method -> {... "CriticalGoalWeight" -> True}: WM -cgclas CG
  // classification.  args[49]; 0 = off (default).  Inert on ground goals.
  mint cg_w = MArgument_getInteger(args[49]);
  thvm_atp_set_use_critical_goal_weight(atp, (u8)(cg_w != 0));
  // Method -> {... "BackwardGoalArgue" -> True}: WM -back backward-argue
  // critical goals (RueckwartigeUeberlappung, Unifikation1.c:1313).
  // args[50]; 0 = off (default).  Existential / CG-paramodulation lane,
  // inert on the universal/ground-goal surface.
  mint back = MArgument_getInteger(args[50]);
  thvm_atp_set_use_backward_goal_argue(atp, (u8)(back != 0));
  // === Waldmeister CP-emission-order knobs (src/atp/_.c).  Each aligns
  // thvm's CP FIFO ages with WM's selection order on the
  // ShefferAxiomsOrAssociativity proxy; all default OFF so the engine +
  // the "Waldmeister"* presets stay byte-identical with these off.  See
  // tools/baselines/wm_align_reports/soa.txt. ===
  // Method -> {... "CPSide" -> True}: WM CP-formation side geometry swap
  // (Unifikation1.c:916-917) -- store each derived unorientable equation
  // with WM's KPLinks=sigma(r_Vater) as the stored LHS.  No setter on
  // AtpState (cf. the bench s->use_cp_side), set the field directly.
  // args[51]; 0 = off (default).
  mint cp_wm_side = MArgument_getInteger(args[51]);
  atp->use_cp_side = (u8)(cp_wm_side != 0);
  // Method -> {... "FlatSubsume" -> True}: WM flatterm-faithful
  // eset-subsume matcher (MO_TermpaarSubsummiertZweites).  args[52];
  // 0 = off (default; standalone regresses soa firstdiv 19->16).
  mint wm_flat_subsume = MArgument_getInteger(args[52]);
  thvm_atp_set_use_flat_subsume(atp, (u8)(wm_flat_subsume != 0));
  // Method -> {... "CommSubsume" -> True}: commutativity-aware E-set
  // subsumption widening.  args[53]; 0 = off (default).  DIAGNOSTIC knob:
  // ON forks soa firstdiv 125->99 and explodes commutative-ring baselines.
  mint wm_comm_subsume = MArgument_getInteger(args[53]);
  thvm_atp_set_use_comm_subsume(atp, (u8)(wm_comm_subsume != 0));
  // Method -> {... "FormationFifo" -> True}: Waldmeister CP-formation FIFO
  // lineage -- the faithful-stack master knob.  CP formation emits natively
  // in WM's U1 order (the single-walk former), so this arms only the shared
  // WM order refinements outside formation: the IR-victim drain-order keys
  // (drain_chainpos / drain_revface) and the distinguished-direction E-set
  // subsumption (eset_distdir).  args[54]; 0 = off (default).
  mint wm_formation_fifo = MArgument_getInteger(args[54]);
  thvm_atp_set_use_formation_fifo(atp, (u8)(wm_formation_fifo != 0));
  // EsetDistdir is auto-on under FormationFifo (set above), so it takes a
  // TRI-STATE override: -1 = Automatic (leave at FormationFifo's value),
  // 0 = force off, 1 = force on.  Only call the setter on an explicit 0/1
  // -- the -1 default must run AFTER FormationFifo and leave its flag
  // untouched.
  // Method -> {... "EsetDistdir" -> True}: WM distinguished-direction E-set
  // subsumption (test each old equation only in its stored orientation;
  // Interreduktion.c:261).  args[55]; -1 = Automatic.
  mint wm_eset_distdir = MArgument_getInteger(args[55]);
  if (wm_eset_distdir >= 0) thvm_atp_set_use_eset_distdir(atp, (u8)(wm_eset_distdir != 0));
  // Method -> {... "TracePack" -> True}: off-heap packed proof trace.
  // The on-heap trace's raw CP terms are ~99.9% of the GC live set on
  // a deep completion (6.6s / 25% of the OrAssociativity bench wall in
  // mid-run collections), so atp_trace_eq_store packs the (lhs, rhs)
  // pairs off-heap at push -- NUM sentinels on-heap, every search-time
  // reader through atp_trace_eq_load -- with the trajectory
  // byte-identical.  thvm_atp_materialize_trace below rebuilds live
  // Term entries post-run, so extraction and the WL lift see a normal
  // Term trace either way.  ON in the "Waldmeister"* presets, matching
  // the C bench default.  args[56]; TRI-STATE: -1 = Automatic (leave
  // thvm_atp_init's default: on-heap, or the THVM_ATP_TRACE_PACK=1
  // env), 0 = force on-heap, 1 = force off-heap.  Applied before any
  // axiom intake / trace push (nothing has run since init).
  mint trace_pack_in = MArgument_getInteger(args[56]);
  if (trace_pack_in >= 0) atp->trace_pack = (u8)(trace_pack_in != 0);
  // Method -> {... "ForceCombinatorOrient" -> True}: force-orient a KBO-
  // unorientable, var-safe, terminating combinator definition (the redex
  // side is detected on either LHS or RHS -- the WL wire SpezNormierung
  // flips the .pr's redex-on-LHS to redex-on-RHS) so goal normalization
  // applies S x y z -> (xz)(yz) unconditionally, as WM -auto's orient(7,x)
  // does.  Closes the BCKWToSKI combinator -auto byte-parity gap through the
  // WL/FEQ path.  Criterion excludes symmetric (nand) axioms + Y fixpoints,
  // so non-combinator theorems are byte-identical.  ON in the "Waldmeister"*
  // presets.  args[57]; -1 = leave default (off), 0 = off, 1 = on.
  mint force_orient_in = MArgument_getInteger(args[57]);
  if (force_orient_in >= 0)
    thvm_atp_set_use_force_def_orient(atp, (u8)(force_orient_in != 0));
  // Record per-step normalization chains so the WL ProofObject
  // builder walks (CP -> NORM_STEP* -> ORIENT) linearly instead of
  // reconstructing it by search.  args[18] gates it: the default (any
  // value but 0, including the historical implicit 1) keeps recording
  // on; 0 routes the search through the fast indexed/flatterm normalize
  // (no per-step TRACE_NORM_STEP push, no skipped heap reset) so a long
  // completion -- the deep Sheffer/Wolfram theorems -- saturates at the
  // C-bench rate.  With recording off the WL builder reconstructs the
  // chain through the emitNorm BFS ($AtpUseChain -> False) using the
  // CP/ORIENT/SIMPLIFY trace DAG, which is recorded regardless.
  mint record_norm = MArgument_getInteger(args[18]);
  thvm_atp_set_record_norm_steps(atp, (u8)(record_norm != 0));
  // ENIGMA dataset capture: when THVM_ATP_CP_DATASET names a file, record
  // per-selected-CP features so a PROVED run can label + append them.
  const char *g_cp_dataset = getenv("THVM_ATP_CP_DATASET");
  if (g_cp_dataset != NULL) thvm_atp_set_record_cp_features(atp, 1u);
  // Optional wall deadline: 0 leaves the saturator unbounded.
  if (wall_seconds > 0.0) {
    thvm_atp_set_wall_deadline(atp, wall_seconds);
  }
  // Method -> "GoalDirected": augment the single-NF goal check with the
  // MNF bidirectional front search.  No-op unless built with -DATP_MNF.
  thvm_atp_set_use_mnf(atp, (u8)(use_mnf != 0));
  thvm_atp_set_max_cp_weight(atp, max_cp_w > 0 ? (u32)max_cp_w : 0u);
  thvm_atp_set_goal_interleave(atp, goal_intl > 0 ? (u32)goal_intl : 0u);
  // Method -> {... "GroundJoin" -> True}: drop ground-joinable critical
  // pairs (sound redundancy criterion).  No-op unless built with
  // -DATP_CP_GROUND_JOIN (the shipped paclet is).
  thvm_atp_set_use_ground_join(atp, (u8)(gnd_join != 0));
  // Method -> {... "SelectionRatio" -> n}: Waldmeister CPdimension
  // fairness ratio (1 FIFO pick per n selections).  0 keeps the default.
  thvm_atp_set_selection_ratio(atp, sel_ratio > 0 ? (u32)sel_ratio : 0u);
  // Method -> {... "AutoMaxWeight" -> b}: growing CP-weight bound
  // (base b + 2*deepest-rule-weight) that defers over-weight CPs to a
  // stash and force-drains them when the queue empties -- keeps the CP
  // queue small without losing completeness.  0 = off.
  mint auto_maxw = MArgument_getInteger(args[12]);
  thvm_atp_set_auto_max_cp_weight(atp, auto_maxw > 0 ? (u32)auto_maxw : 0u);
  // Method -> "Waldmeister" / {... "RHSInterreduce" -> True}: Waldmeister-
  // faithful right-hand-side interreduction (IR_InterreduktionRechts).
  // Keeps the rule set fully reduced so the CP queue stays small -- the
  // lever the deep Sheffer/Wolfram theorems need.  0 = off (default).
  mint rhs_ir = MArgument_getInteger(args[13]);
  thvm_atp_set_use_rhs_interreduce(atp, (u8)(rhs_ir != 0));
  // Method -> "Waldmeister" / {... "UnfailingCP" -> True}: both-faces
  // superposition of unorientable equations (unfailing completion's
  // completeness requirement).  THE lever that makes the deep Sheffer /
  // Wolfram theorems reachable.  0 = off (default lhs-only overlap).
  mint unf_cp = MArgument_getInteger(args[14]);
  thvm_atp_set_use_unfailing_cp(atp, (u8)(unf_cp != 0));
  // Method -> {... "LazyNormalize" -> True}: DISCOUNT-style deferred
  // CP normalization.  Engine lever already in
  // src/atp/_.c:7012 (thvm_atp_set_use_lazy_normalize); the saturation
  // loop's lazy push site (~line 11238) gates on this + !use_mnf.
  // 0 = off (default eager push-normalize, engine byte-identical).
  thvm_atp_set_use_lazy_normalize(atp, (u8)(lazy_norm_mode != 0));
  // Method -> "Waldmeister": periodic full-rule-set CP-queue interreduction
  // (Waldmeister KPV_KPMengeInterreduzieren) -- purges queued CPs that have
  // become joinable through the growing rule set so the heap-min selection
  // tracks live, irreducible CPs.  0 = off (default), engine byte-identical.
  mint cp_set_ir = MArgument_getInteger(args[15]);
  thvm_atp_set_cp_set_interreduce(atp, (u8)(cp_set_ir != 0));
  // Bachmair-Dershowitz connectedness CP deletion (Twee section 6.2):
  // drop a CP whose two sides join through terms strictly below the
  // peak.  0 = off (default), engine byte-identical.
  mint conn = MArgument_getInteger(args[16]);
  thvm_atp_set_use_connectedness(atp, (u8)(conn != 0));
  // Method -> {... "LRS" -> True}: Vampire Limited Resource Strategy
  // (Riazanov & Voronkov, JSC 36, 2003).  When a wall deadline is set,
  // periodically prune CPs above the predicted-reachable weight horizon
  // so the saturator concentrates effort on the budget-tractable subset.
  // args[19].  0 = off, engine byte-identical.
  mint use_lrs = MArgument_getInteger(args[19]);
  thvm_atp_set_use_lrs(atp, (u8)(use_lrs != 0));
  // Method -> {... "SetOfSupport" -> True}: bias the CP-queue heap
  // toward CPs whose terms share symbols with the goal.  args[20].
  // 0 = off.  Set BEFORE goal so the symbol mask snapshot is taken
  // after thvm_atp_set_goal below.  (Actual mask init happens inside
  // thvm_atp_set_use_sos which reads s->goal_lhs/rhs, so we re-call
  // it after the goal is set.)
  mint use_sos = MArgument_getInteger(args[20]);
  // Method -> {... "ForwardSubsume" -> True}: drop the rule add when
  // an already-stored rule subsumes it (Vampire --forward_subsumption
  // analog, unit-only).  Sound + completeness-preserving.  args[21].
  // 0 = off (engine byte-identical).
  mint use_fwd_sub = MArgument_getInteger(args[21]);
  thvm_atp_set_use_fwd_subsume(atp, (u8)(use_fwd_sub != 0));
  // Method -> {... "BackwardSubsume" -> True}: soft-delete existing
  // rules subsumed by the newly-added one.  args[22].  0 = off
  // (engine byte-identical).  Vampire bs=unit_only analog.
  mint use_bwd_sub = MArgument_getInteger(args[22]);
  thvm_atp_set_use_bwd_subsume(atp, (u8)(use_bwd_sub != 0));
  // Method -> {... "BackwardDemod" -> True}: Vampire bd=all analog
  // (LHS half).  args[23].  0 = off (engine byte-identical).
  mint use_bwd_demod = MArgument_getInteger(args[23]);
  thvm_atp_set_use_bwd_demod(atp, (u8)(use_bwd_demod != 0));
  // INCR_IR + CP_INDEX (0a98478e, d86fa599 in the C bench): pure perf
  // wins, byte-identical PROOF output by construction (incremental
  // discrimination-tree rebuilds + skip-CP-on-no-new-rule-top-sym).
  // Always-on in the WL bridge: every Method that fires up the C engine
  // benefits, no option plumbing churn.  Both can be force-disabled
  // via env THVM_ATP_INCR_IR=0 / THVM_ATP_CP_INDEX=0.
  {
    const char *iir = getenv("THVM_ATP_INCR_IR");
    if (iir == NULL || !(iir[0] == '0' && iir[1] == '\0')) {
      thvm_atp_set_use_incr_ir(atp, 1u);
    }
    const char *cpi = getenv("THVM_ATP_CP_INDEX");
    if (cpi == NULL || !(cpi[0] == '0' && cpi[1] == '\0')) {
      thvm_atp_set_use_cp_index(atp, 1u);
    }
  }

  if (!atp_wire_install_axioms(atp, &wire)) {
    ATP_RP_ERR("install-axioms");
    g_rp_atp = NULL;
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
#ifdef THVM_ATP_AC
  if (getenv("THVM_ATP_AUTO_AC_DEBUG") != NULL) {
    for (u32 i = 0; i < n_ax; i++) {
      Term lhs = atp_wire_ax_lhs(&wire, i);
      Term rhs = atp_wire_ax_rhs(&wire, i);
      fprintf(stderr, "[bridge] ax%u: lhs.tag=%u ext=%u  rhs.tag=%u ext=%u\n",
              i, term_tag(lhs), term_ext(lhs),
              term_tag(rhs), term_ext(rhs));
    }
    for (u32 g = 0; g < wire.n_goals; g++) {
      Term gl = atp_wire_goal_lhs(&wire, g);
      Term gr = atp_wire_goal_rhs(&wire, g);
      fprintf(stderr, "[bridge] goal%u: lhs.tag=%u ext=%u  rhs.tag=%u ext=%u\n",
              g, term_tag(gl), term_ext(gl),
              term_tag(gr), term_ext(gr));
    }
  }
#endif
#ifdef THVM_ATP_AC
  // THVM_ATP_AUTO_AC=1 opts the saturation into Bachmair-Plaisted AC
  // reasoning when the axiom analyzer surfaces an AC top symbol (both
  // commutative AND associative).  Default off (env unset or != "1")
  // resets ac_mask to 0 -- the mask is engine-global and could
  // otherwise leak from a previous run.  All AC gates
  // (atp_ordered_try_top extension, atp_overlap_ij CP extension,
  // goal-check AC-eq short-circuit) read ac_mask and stay dormant at
  // 0, so the default build remains byte-identical to a non-AC paclet.
  // Env-var rather than an argument-slot lets a user opt in via
  // Environment["THVM_ATP_AUTO_AC", "1"] without a LibraryFunctionLoad
  // signature change.
  {
    const char *ac_ev = getenv("THVM_ATP_AUTO_AC");
    if (ac_ev != NULL && ac_ev[0] == '1' && n_ax > 0u) {
      Term ax_lhs[ATP_PROOF_MAX_STEPS];
      Term ax_rhs[ATP_PROOF_MAX_STEPS];
      u32 cap = (u32)(sizeof ax_lhs / sizeof ax_lhs[0]);
      u32 m   = n_ax < cap ? n_ax : cap;
      for (u32 i = 0; i < m; i++) {
        ax_lhs[i] = atp_wire_ax_lhs(&wire, i);
        ax_rhs[i] = atp_wire_ax_rhs(&wire, i);
      }
      thvm_atp_auto_ac(ax_lhs, ax_rhs, m);
    } else {
      thvm_atp_set_ac_mask(0ull);
    }
  }
#endif
  // Set the goal(s).  Completion mode (n_goals == 0, or a (0, 0)
  // single-goal pair) means "no goal" -- the engine then saturates the
  // axioms until the queue empties (a finite complete system) or the
  // step/wall budget is hit, and the caller reads the derived rule set
  // (MainRules) as the completion lemmas.  goal_check returns
  // ATP_RUNNING whenever no goal is set, so the run is bounded only by
  // MaxSteps / TimeConstraint.
  if (!atp_wire_install_goals(atp, &wire)) {
    ATP_RP_ERR("install-goals");
    g_rp_atp = NULL;
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
  // Keep the encoder-built wire terms alive across the run's GCs.  The
  // wire's Int64 array holds Term HANDLES the WL encoder allocated
  // BEFORE this call; they are read again AFTER the run (the EXT-state
  // re-seed below), but the collector only roots the AtpState's own
  // terms -- any collection (the in-loop heap-pressure passes or the
  // post-run Cheney pass) would leave GC_FWD_TAG stubs at the wire
  // cells.  Seeding EXT from a stubbed handle silently degrades it to
  // an arity-0 constant C-side (term_ctr_n's NUM guard) and, worse,
  // emits the stub handle into the output steps, where the WL decoder
  // reads the forwarding cell's val as an arity (~2^27) and dies
  // building the child Table (28GB kernel kill, macOS SIGKILL).
  // Register a live copy of every wire handle as extra GC roots; every
  // collect relocates them in place.
  u32   n_wire_live = 2u * n_ax + 2u * wire.n_goals;
  Term *wire_live   = (Term *)malloc((size_t)(n_wire_live > 0u
                                              ? n_wire_live : 1u)
                                     * sizeof(Term));
  g_rp_wire = wire_live;
  if (wire_live == NULL) {
    ATP_RP_ERR("wire-live-alloc");
    g_rp_atp = NULL;
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
  for (u32 i = 0; i < n_ax; i++) {
    wire_live[2u * i + 0u] = atp_wire_ax_lhs(&wire, i);
    wire_live[2u * i + 1u] = atp_wire_ax_rhs(&wire, i);
  }
  // Wire probe (THVM_ATP_RECYCLE_DEBUG): structural hashes of what the
  // engine actually received.  ax_h folds every axiom side; gl/gr are the
  // first goal's sides.  triv=1 flags a goal that arrived pre-joined.
  if (atp_rp_dbg()) {
    u64 ax_h = 1469598103934665603ULL;
    for (u32 i = 0; i < n_ax; i++) {
      ax_h ^= atp_rp_hash_term(atp_wire_ax_lhs(&wire, i), 0u);
      ax_h *= 1099511628211ULL;
      ax_h ^= atp_rp_hash_term(atp_wire_ax_rhs(&wire, i), 0u);
      ax_h *= 1099511628211ULL;
    }
    u64 gl = 0, gr = 0;
    if (wire.n_goals > 0u) {
      gl = atp_rp_hash_term(atp_wire_goal_lhs(&wire, 0), 0u);
      gr = atp_rp_hash_term(atp_wire_goal_rhs(&wire, 0), 0u);
    }
    fprintf(stderr,
            "[atp-rp-goal] n_ax=%u n_goals=%u ax_h=%016llx gl=%016llx "
            "gr=%016llx triv=%d\n",
            n_ax, wire.n_goals, (unsigned long long)ax_h,
            (unsigned long long)gl, (unsigned long long)gr,
            (int)(wire.n_goals > 0u && gl == gr));
    fflush(stderr);
  }
  for (u32 g = 0; g < wire.n_goals; g++) {
    wire_live[2u * n_ax + 2u * g + 0u] = atp_wire_goal_lhs(&wire, g);
    wire_live[2u * n_ax + 2u * g + 1u] = atp_wire_goal_rhs(&wire, g);
  }
  atp->gc_extra_roots   = wire_live;
  atp->n_gc_extra_roots = n_wire_live;
  // Apply SoS AFTER the goal is set so the symbol-mask snapshot
  // includes the goal-side labels (union over all conjuncts).
  thvm_atp_set_use_sos(atp, (u8)(use_sos != 0));

  // Method -> {... "RandomRatio" -> n, "RandomSeed" -> u64}: Vampire-
  // style random CP-selection.  Default 0/0 = off, engine byte-identical.
  // args[26] = ratio, args[27] = seed.  Seed applied before ratio so the
  // first random pick is reproducible.
  mint random_ratio_in = MArgument_getInteger(args[26]);
  mint random_seed_in  = MArgument_getInteger(args[27]);
  thvm_atp_set_random_seed(atp, (u64)random_seed_in);
  thvm_atp_set_random_modulo(atp, random_ratio_in > 0 ? (u32)random_ratio_in : 0u);

  // === CLI-parity engine knobs (the FindProof KNOBS[] rows that were
  // env-only): each is TRI-STATE -- -1 = Automatic (leave
  // thvm_atp_init's default, which already honors the matching
  // THVM_ATP_* env), 0 = force off, positive = force on -- so an unset
  // Method suboption keeps the engine byte-identical AND env-driven
  // CLI parity runs keep working through the WL bridge. ===

  // Method -> {... "SimplerJoin" -> True | 2}: Twee's simplerThan-gated
  // CP join discipline (Join.hs allSteps; CLI --simpler-join / env
  // THVM_ATP_SIMPLER_JOIN).  1 = generation-time treatment AND
  // selection; 2 = selection-only (Twee's own placement -- consider
  // runs at dequeue), skipping the per-generated-CP push tax.
  // args[58].
  mint simpler_join_in = MArgument_getInteger(args[58]);
  if (simpler_join_in >= 0) {
    atp->use_simpler_join =
        (simpler_join_in == 2) ? 2u : (u8)(simpler_join_in != 0);
  }
  // Method -> {... "EncompassDemod" -> True}: Twee reducesSkolem
  // encompassment demodulation -- an unorientable skolem-ground
  // equation may rewrite left-to-right at positions where the redex
  // STRICTLY ENCOMPASSES the LHS (CLI --encompass-demod / env
  // THVM_ATP_ENCOMPASS; see thvm.h use_encompass_demod).  args[59].
  mint encompass_in = MArgument_getInteger(args[59]);
  if (encompass_in >= 0) atp->use_encompass_demod = (u8)(encompass_in != 0);
  // Method -> {... "GoalNarrow" -> True}: ground-congruence-closure +
  // goal-cone e-matching endgame (src/atp/goal_narrow.c; CLI
  // --goal-narrow / env THVM_ATP_GOAL_NARROW).  The gn-* tuning caps
  // (stride / iters / node caps) stay env-only -- their defaults are
  // the tuned CLI values.  args[60].
  mint goal_narrow_in = MArgument_getInteger(args[60]);
  if (goal_narrow_in >= 0)
    thvm_atp_set_use_goal_narrow(atp, (u8)(goal_narrow_in != 0));
  // Method -> {... "CPSetIRBudget" -> percent}: Twee's renormalise task
  // discipline for the CP-set interreduction sweep (freq 10s +
  // budget% + 20%-dead sample trigger, Twee.hs:978 / Task.hs; Twee's
  // default share is 5).  Non-zero swaps the rule-count period gate;
  // pair with "CPSetInterreduce" -> True (the sweep master).  CLI
  // --cp-set-ir-budget / env THVM_ATP_CP_SET_IR_BUDGET.  args[61];
  // <= 0 leaves the period discipline.
  mint cp_set_ir_budget_in = MArgument_getInteger(args[61]);
  if (cp_set_ir_budget_in > 0) atp->cp_set_ir_budget = (u32)cp_set_ir_budget_in;
  // Method -> {... "PopRulesOnly" -> True}: Twee pop-join base
  // discipline -- the pop-time BASE normalize is oriented-rules-only
  // (no ungated doE), so proof-critical unorientable lemmas are not
  // joined away; the unorientable tree participates only through the
  // gated simpler-join pass.  Compose with "SimplerJoin" for the full
  // Twee verdict.  CLI --pop-rules-only / env THVM_ATP_POP_RULES_ONLY.
  // args[62].
  mint pop_rules_only_in = MArgument_getInteger(args[62]);
  if (pop_rules_only_in >= 0)
    atp->use_pop_rules_only = (u8)(pop_rules_only_in != 0);
  // Method -> {... "GjDeleteRule" -> True}: Twee interreduce1
  // rule-delete port (a ground-joinable rule is DELETED rather than
  // sterilized; diverges from WM).  CLI --gj-delete-rule / env
  // THVM_ATP_GJ_DELETE_RULE.  The gj-budget / gj-index caps stay
  // env-only.  args[63].
  mint gj_delete_rule_in = MArgument_getInteger(args[63]);
  if (gj_delete_rule_in >= 0)
    atp->use_gj_delete_rule = (u8)(gj_delete_rule_in != 0);
  // Method -> {... "FullInterreduce" -> True}: Twee full-R
  // interreduction port (every rule re-reduced against the whole
  // system after each addition; diverges from WM's incremental
  // discipline).  CLI --full-interreduce / env
  // THVM_ATP_FULL_INTERREDUCE.  args[64].
  mint full_ir_in = MArgument_getInteger(args[64]);
  if (full_ir_in >= 0) atp->use_full_interreduce = (u8)(full_ir_in != 0);

  g_atp_abort_libData = libData;
  thvm_atp_abort_hook = atp_abort_cb;
  /* Iter 133 (workflow plan step 1): bypass the parent-process QoS
   * clamp by installing THREAD_TIME_CONSTRAINT_POLICY on the calling
   * thread for the duration of thvm_atp_run.  This is the mechanism
   * CoreAudio uses to pin its render thread to the performance
   * cluster on Apple Silicon; unlike pthread_set_qos_class_self_np
   * (which is clamped by the parent's QoS hint), the realtime policy
   * is a hard scheduler directive -- in principle.  In practice on
   * a 25s sustained completion the (7ms/9ms) audio-style window makes
   * the kernel THROTTLE the thread, so AndAssociativity goes from
   * 26s Proved to 60s TimedOut with the policy installed.  Kept opt-in
   * (THVM_ATP_PCORE_RT=1) for shorter workloads + future tuning of
   * (period, computation, constraint); default OFF. */
#ifdef __APPLE__
  static int g_do_pcore_rt = -1;
  if (g_do_pcore_rt < 0) {
    const char *evrt = getenv("THVM_ATP_PCORE_RT");
    g_do_pcore_rt = (evrt != NULL && evrt[0] == '1') ? 1 : 0;
  }
  static mach_timebase_info_data_t g_tbi = {0, 0};
  if (g_tbi.denom == 0) mach_timebase_info(&g_tbi);
  thread_time_constraint_policy_data_t saved_tc = {0, 0, 0, 0};
  thread_extended_policy_data_t saved_ext = {1};
  int rt_pinned = 0;
  thread_port_t self_port = mach_thread_self();
  if (g_do_pcore_rt && g_tbi.denom != 0) {
    /* CoreAudio-style 10ms period, 7ms compute, 9ms constraint, preemptible.
     * Reads as P-core-mandatory to the macOS scheduler. */
    uint64_t period_abs      = ((uint64_t)10000000ULL * g_tbi.denom) / g_tbi.numer;
    uint64_t computation_abs = ((uint64_t)7000000ULL  * g_tbi.denom) / g_tbi.numer;
    uint64_t constraint_abs  = ((uint64_t)9000000ULL  * g_tbi.denom) / g_tbi.numer;
    thread_time_constraint_policy_data_t tc;
    tc.period      = (uint32_t)period_abs;
    tc.computation = (uint32_t)computation_abs;
    tc.constraint  = (uint32_t)constraint_abs;
    tc.preemptible = TRUE;
    if (thread_policy_set(self_port, THREAD_TIME_CONSTRAINT_POLICY,
            (thread_policy_t)&tc, THREAD_TIME_CONSTRAINT_POLICY_COUNT)
        == KERN_SUCCESS) {
      rt_pinned = 1;
    }
  }
  /* Fall back to the QoS bump only when RT didn't take.  The two
   * paths conflict (mixing produces UNSPECIFIED scheduling). */
  static int g_do_qos = -1;
  if (g_do_qos < 0) {
    const char *evq = getenv("THVM_ATP_QOS_BUMP");
    g_do_qos = (evq != NULL && evq[0] == '1') ? 1 : 0;
  }
  qos_class_t saved_qos = QOS_CLASS_UNSPECIFIED;
  int saved_rel_prio = 0;
  int qos_bumped = 0;
  if (!rt_pinned && g_do_qos) {
    pthread_get_qos_class_np(pthread_self(), &saved_qos, &saved_rel_prio);
    if (pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0) {
      qos_bumped = 1;
    }
  }
#endif
  /* Iter 132 phase timing -- probe per-phase wall to localize the
   * paclet-vs-bench overhead.  Enable with THVM_ATP_PHASETIME=1; the
   * THVM_ATP_TIME_SPLIT umbrella (the WL-side reconstruction split)
   * turns it on too so one env var covers the whole tail. */
  static int g_phase = -1;
  if (g_phase < 0) {
    const char *evp = getenv("THVM_ATP_PHASETIME");
    g_phase = (evp != NULL && evp[0] == '1') ? 1 : 0;
    if (!g_phase && getenv("THVM_ATP_TIME_SPLIT") != NULL) g_phase = 1;
  }
  struct timespec _tp0, _tp1;
  if (g_phase) clock_gettime(CLOCK_MONOTONIC, &_tp0);
  /* Per-phase wall marks: each print is the delta since the previous
   * mark, so the post-run tail (GC / cone / materialize / extract /
   * encode) splits into its components. */
#define ATP_PHASE_MARK(label)                                              \
  do {                                                                     \
    if (g_phase) {                                                         \
      clock_gettime(CLOCK_MONOTONIC, &_tp1);                               \
      double _d = (_tp1.tv_sec - _tp0.tv_sec)                              \
                + (_tp1.tv_nsec - _tp0.tv_nsec) / 1e9;                     \
      fprintf(stderr, "[atp-phase] %s: %.3fs n_trace=%u\n", (label), _d,   \
              atp->n_trace);                                               \
      _tp0 = _tp1;                                                         \
    }                                                                      \
  } while (0)
  /* Engine phase tiles (pop-norm / cp-gen / push-norm / interreduce /
   * goal-check) accumulate only under g_atp_phase_enabled -- flip it on
   * for the run so the [atp-phase] line can attribute the engine wall
   * the same way the bench's THVM_ATP_PROFILE=1 printout does. */
  extern u8  g_atp_phase_enabled;
  extern u64 g_atp_phase_us_pop_normalize, g_atp_phase_us_cp_gen,
             g_atp_phase_us_push_normalize, g_atp_phase_us_interreduce,
             g_atp_phase_us_goal_check, g_atp_phase_us_cp_set_ir;
  if (g_phase) g_atp_phase_enabled = 1u;
  // THVM_ATP_PROFILE: the shared phase report (src/atp/profile.c) after the run.
  u8 profile = thvm_atp_profile_arm();
  struct timespec prof0, prof1;
  clock_gettime(CLOCK_MONOTONIC, &prof0);
  AtpStatus st = thvm_atp_run(atp);
  if (profile) {
    clock_gettime(CLOCK_MONOTONIC, &prof1);
    thvm_atp_profile_print(atp, (double)(prof1.tv_sec - prof0.tv_sec) +
                                1e-9 * (double)(prof1.tv_nsec - prof0.tv_nsec));
    fflush(stdout);
  }
  if (g_phase) {
    extern u64 g_atp_gc_us, g_atp_gc_n;
    clock_gettime(CLOCK_MONOTONIC, &_tp1);
    double d = (_tp1.tv_sec - _tp0.tv_sec) + (_tp1.tv_nsec - _tp0.tv_nsec)/1e9;
    fprintf(stderr, "[atp-phase] thvm_atp_run: %.3fs steps=%u n_rules=%u n_cps=%u n_trace=%u alloc=%llu gc=%llu/%.2fs status=%d rt_pin=%d qos_bump=%d\n",
            d, atp->step, atp->n_rules, atp->n_cps, atp->n_trace,
            (unsigned long long)atp_alloc_cells(atp),
            (unsigned long long)g_atp_gc_n, g_atp_gc_us / 1e6, (int)st,
#ifdef __APPLE__
            rt_pinned, qos_bumped);
#else
            0, 0);
#endif
    fprintf(stderr, "[atp-phase] tiles: pop-norm=%.2fs cp-gen=%.2fs "
            "push-norm=%.2fs interreduce=%.2fs goal-check=%.2fs cp-set-ir=%.2fs\n",
            g_atp_phase_us_pop_normalize / 1e6, g_atp_phase_us_cp_gen / 1e6,
            g_atp_phase_us_push_normalize / 1e6, g_atp_phase_us_interreduce / 1e6,
            g_atp_phase_us_goal_check / 1e6, g_atp_phase_us_cp_set_ir / 1e6);
    _tp0 = _tp1;
  }
  // Post-run Cheney pass: a PROVED saturation leaves the arena full of
  // per-step garbage (OrAssociativity: 268M cells allocated, live set
  // far smaller with the off-heap trace) and the extraction below
  // allocates WL-bound Terms -- without a collect it dies at the very
  // end (the long-standing post-PROVED extraction exhaustion).
  thvm_atp_gc_collect(atp);
  ATP_PHASE_MARK("post-run-gc");
  // Post-PROVED, wrapper-only proof-cone re-derivation: with RecordNorm
  // off, goal-family ORIENT / SIMPLIFY entries carry unrecorded engine
  // normalizations the WL lift cannot BFS-bridge (retired rules,
  // ordered grounding steps).  Replay them over the historical rule
  // set R(ti) and splice NORM_STEP chains into the trace BEFORE
  // materialization, so resolveTrace inherits the chain instead of
  // failing at emitNorm.no-rewrite-path.  Zero engine-loop impact.
  if (st == ATP_PROVED) thvm_atp_record_goal_cone(atp);
  ATP_PHASE_MARK("goal-cone");
#ifdef __APPLE__
  /* Restore the thread's scheduling policy before returning to the
   * caller; otherwise the WolframKernel's normal evaluation would
   * keep running under the RT directive. */
  if (rt_pinned) {
    thread_extended_policy_data_t ext = {1};  /* timeshare=TRUE */
    thread_policy_set(self_port, THREAD_EXTENDED_POLICY,
        (thread_policy_t)&ext, THREAD_EXTENDED_POLICY_COUNT);
  }
  if (qos_bumped) {
    pthread_set_qos_class_self_np(saved_qos, saved_rel_prio);
  }
  mach_port_deallocate(mach_task_self(), self_port);
#endif
  thvm_atp_abort_hook = NULL;
  g_atp_abort_libData = NULL;
  if (st == ATP_ABORTED) {
    ATP_RP_ERR("aborted");
    atp->gc_extra_roots   = NULL;
    atp->n_gc_extra_roots = 0u;
    g_rp_wire = NULL;
    free(wire_live);
    g_rp_atp = NULL;
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }

  // Rebuild the off-heap packed proof-trace (THVM_ATP_TRACE_PACK) into
  // live Term entries now the search has terminated -- kept packed during
  // saturation to avoid the proof-trace GC-heap blowup, materialized once
  // here so the extractor + WL reader below see a normal Term trace.
  thvm_atp_materialize_trace(atp);
  ATP_PHASE_MARK("materialize-trace");

  // (1) MAIN-state proof extraction: re-normalize both goal sides
  // under the completion-saturated R, recording every forward
  // rewrite.  A hard goal's chain cites completion-derived rules,
  // each with an r_trace[] lineage into the trace DAG.  A multi-goal
  // run extracts one chain per conjunct off the shared R, goal-tagged
  // in `side` (see atp_extract_goal_chains).
  static AtpProofStep proof[ATP_PROOF_MAX_STEPS];
  // The alias conjunct at the end of the run: in a multi-goal run the
  // MNF search works on it, so a proof the MNF search closed closed it
  // (atp_extract_goal_chains moves the alias as it walks the conjuncts).
  u32 alias_g = ATP_MAX_GOALS;
  for (u32 g = 0; g < atp->n_goals; g++) {
    if (atp->goals_lhs[g] == atp->goal_lhs && atp->goals_rhs[g] == atp->goal_rhs) {
      alias_g = g;
      break;
    }
  }
  u32 n_steps  = atp_extract_goal_chains(atp, proof, ATP_PROOF_MAX_STEPS);
  ATP_PHASE_MARK("main-extract");
  u32 n_rules  = atp->n_rules;
  u32 n_trace  = atp->n_trace;

  // ENIGMA dataset: a PROVED run labels its selected CPs by trace-DAG
  // reachability from the goal-closing step, then appends them to the
  // dataset file (header written only if the file is new).
  if (g_cp_dataset != NULL && st == ATP_PROVED) {
    thvm_atp_cp_label(atp);
    static int g_cp_header_done = 0;
    thvm_atp_cp_dataset_append(atp, g_cp_dataset, !g_cp_header_done);
    g_cp_header_done = 1;
  }

  // (2) EXT-state proof extraction: a separate state whose R is the
  // input axioms oriented once -- no completion, no interreduction.
  // An axiom-confluent goal closes here over the axioms themselves,
  // giving a verifier-friendly axiom-cited chain.
  // (1b) MNF proof extraction: a symmetric goal closed by the MNF
  // front search has no single-NF chain (n_steps == 0) -- the GREEN
  // and RED parent chains up from the join term carry the proof
  // instead.  Extracted against the same completion-saturated R.
  static AtpProofStep mnf_proof[ATP_PROOF_MAX_STEPS];
  u32 mnf_n_steps = 0;
#ifdef ATP_MNF
  // Single-goal only: the MNF front set is seeded from the alias goal
  // pair, so a multi-goal run has no one front set covering every
  // conjunct -- an MNF-only conjunct surfaces as a per-goal extraction
  // gap the WL side degrades on instead.
  if (use_mnf && st == ATP_PROVED && n_steps == 0 && atp->n_goals <= 1u) {
    mnf_n_steps = thvm_atp_mnf_proof_extract(atp, mnf_proof,
                                             ATP_PROOF_MAX_STEPS);
  }
  // A multi-goal run whose alias conjunct has no single-NF chain was
  // closed there by the MNF search: extract that conjunct's MNF chain,
  // goal-tagged (side 2*g + side) like the conjunct chains, so the WL
  // lift cites it for that conjunct alone.
  if (use_mnf && st == ATP_PROVED && atp->n_goals > 1u && alias_g < atp->n_goals) {
    u32 in_alias = 0u;
    for (u32 k = 0; k < n_steps; k++) {
      if (proof[k].side / 2u == alias_g) in_alias++;
    }
    if (in_alias == 0u) {
      atp->goal_lhs = atp->goals_lhs[alias_g];
      atp->goal_rhs = atp->goals_rhs[alias_g];
      mnf_n_steps = thvm_atp_mnf_proof_extract(atp, mnf_proof, ATP_PROOF_MAX_STEPS);
      for (u32 k = 0; k < mnf_n_steps; k++) {
        mnf_proof[k].side = 2u * alias_g + mnf_proof[k].side;
      }
    }
  }
#endif

  static AtpProofStep ext_proof[ATP_PROOF_MAX_STEPS];
  u32 ext_n_steps = 0, ext_n_rules = 0;
  AtpState *ext = NULL;
  // EXT proof extraction is only meaningful for PROVED status -- the
  // axiom-cited chain reconstruction needs a closed proof to walk back
  // through.  For TimedOut / Saturated / Aborted runs this block is
  // wasted work AND a known hang trigger: after the main saturator times
  // out, the ext state's freshly-init'd KBO state shares the persistent
  // memo with the timed-out main state and atp_compare on the first
  // axiom add can spin without polling wall_deadline.  Gate on PROVED.
  // Iter 132 diagnostic: temporarily skip EXT-state extraction to
  // isolate where the ~10s paclet overhead vs the C-bench wall is
  // spent.  Set THVM_ATP_SKIP_EXT=1 to skip; default is the historical
  // path.  When skipping, downstream extractors fall back to the
  // completion-chain dataset (no axiom-cited ext lemmas).
  static int g_skip_ext = -1;
  if (g_skip_ext < 0) {
    const char *ev = getenv("THVM_ATP_SKIP_EXT");
    g_skip_ext = (ev != NULL && ev[0] == '1') ? 1 : 0;
  }
  if (!g_skip_ext && st == ATP_PROVED) {
    // Seed the EXT state from `wire_live` -- the GC-rooted copies of
    // the encoder-built wire handles (see the registration above).
    // The raw wire array's handles are stale after any collection
    // (forwarding stubs); wire_live was relocated in place by every
    // collect, so these reads see live terms.
    ext = thvm_atp_init(&wl_kbo_p, (u32)max_steps);
    g_rp_ext = ext;
    if (ext != NULL) {
      ext->wall_deadline_us = atp->wall_deadline_us;
      for (u32 i = 0; i < n_ax; i++) {
        Term lhs = wire_live[2u * i + 0u];
        Term rhs = wire_live[2u * i + 1u];
        if (atp_wire_ax_flag(&wire, i) == 1) {
          thvm_atp_install_oriented_rule(ext, lhs, rhs);
        } else {
          thvm_atp_orient_and_add(ext, lhs, rhs);
        }
      }
      // The same goal set as the main state; a multi-goal run extracts
      // one axiom-cited chain per conjunct, goal-tagged in `side`.
      if (wire.n_goals == 1u) {
        Term gl = wire_live[2u * n_ax + 0u];
        Term gr = wire_live[2u * n_ax + 1u];
        if (gl != 0u || gr != 0u) thvm_atp_set_goal(ext, gl, gr);
      } else if (wire.n_goals > 1u) {
        Term gls[ATP_MAX_GOALS], grs[ATP_MAX_GOALS];
        for (u32 g = 0; g < wire.n_goals; g++) {
          gls[g] = wire_live[2u * n_ax + 2u * g + 0u];
          grs[g] = wire_live[2u * n_ax + 2u * g + 1u];
        }
        thvm_atp_set_goals(ext, gls, grs, wire.n_goals);
      }
      ext_n_steps = atp_extract_goal_chains(ext, ext_proof,
                                            ATP_PROOF_MAX_STEPS);
      ext_n_rules = ext->n_rules;
      ATP_PHASE_MARK("ext-extract");
      if (getenv("THVM_ATP_TIME_SPLIT") != NULL) {
        for (u32 i = 0; i < ext_n_steps && i < 8u; i++) {
          fprintf(stderr,
                  "[ext-step %u] side=%u rule=%u fwd=%u pos_len=%u "
                  "before<=%u after<=%u braw=%llx araw=%llx\n",
                  i, ext_proof[i].side, ext_proof[i].rule,
                  (u32)ext_proof[i].fwd, (u32)ext_proof[i].pos_len,
                  wl_atp_tree_count_upto(ext_proof[i].before, 1000000u),
                  wl_atp_tree_count_upto(ext_proof[i].after, 1000000u),
                  (unsigned long long)ext_proof[i].before,
                  (unsigned long long)ext_proof[i].after);
        }
      }
    }
  }

  // Each goal side's normal form under the final R and E.  A goal t == C
  // with C a fresh constant never closes, so its left normal form is the
  // simplified t (Waldmeister's simplify mode; see
  // TKnuthBendixCompletion).
  Term nf[2u * ATP_MAX_GOALS];
  u32  n_nf = 0u;
  atp->wall_deadline_us = 0u;   // the run is over; normalize to the end
  for (u32 g = 0; g < atp->n_goals; g++) {
    nf[n_nf++] = thvm_atp_normal_form(atp, atp->goals_lhs[g]);
    nf[n_nf++] = thvm_atp_normal_form(atp, atp->goals_rhs[g]);
  }
  ATP_PHASE_MARK("goal-nf");

  // Size the output: 8-int header + main blocks + ext blocks + the
  // MNF steps block + the goal normal forms.  A trace entry's pos_len
  // is its TRACE_CP superposition-path length (0 for AXIOM / ORIENT /
  // SIMPLIFY).
  mint out_len = 8 + 2 * (mint)n_rules + (mint)n_rules
               + 2 * (mint)ext_n_rules;
  // Exactly what the trace writer below emits (a TRACE_CP entry can carry
  // more children than it writes), so the blocks after the trace end the
  // wire and a reader may find them from its end.
  for (u32 i = 0; i < n_trace; i++) {
    Term e = atp->trace[i];
    u32  arity   = term_ctr_n(e);
    u32  pos_len = (arity > 5u) ? (u32)term_val(term_ctr_at(e, 4)) : 0u;
    out_len += 6 + (mint)pos_len + (term_ext(e) == TRACE_NORM_STEP ? 2 : 0);
  }
  for (u32 i = 0; i < n_steps; i++)     out_len += 6 + (mint)proof[i].pos_len;
  for (u32 i = 0; i < ext_n_steps; i++) out_len += 6 + (mint)ext_proof[i].pos_len;
  for (u32 i = 0; i < mnf_n_steps; i++) out_len += 6 + (mint)mnf_proof[i].pos_len;
  out_len += 1 + (mint)n_nf + (mint)n_rules;

  if (g_phase) {
    fprintf(stderr, "[atp-phase] wire out_len=%lld (%.1f MB)\n",
            (long long)out_len, (double)out_len * 8.0 / 1048576.0);
  }
  ATP_PHASE_MARK("wire-size");
  mint dims[1] = {out_len};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *odata = (int64_t *)naf->MNumericArray_getData(out);
  odata[0] = (int64_t)st;
  odata[1] = (int64_t)n_rules;
  odata[2] = (int64_t)n_trace;
  odata[3] = (int64_t)atp->n_cps;
  odata[4] = (int64_t)n_steps;
  odata[5] = (int64_t)ext_n_rules;
  odata[6] = (int64_t)ext_n_steps;
  odata[7] = (int64_t)mnf_n_steps;
  mint w = 8;

  // MAIN rules block: lhs_i, rhs_i (the completed rule set R).
  for (u32 i = 0; i < n_rules; i++) {
    odata[w++] = (int64_t)atp->lhs[i];
    odata[w++] = (int64_t)atp->rhs[i];
  }
  // MAIN r_trace block: the trace index that birthed each rule.
  for (u32 i = 0; i < n_rules; i++) odata[w++] = (int64_t)atp->r_trace[i];

  // MAIN trace block: each entry is a TAG_CTR(reason)[NUM(pa),
  // NUM(pb), lhs, rhs, (NUM(pos_len), NUM(pos_0), ...)] -- see
  // atp_trace_push / atp_trace_push_cp.  TRACE_CP entries carry the
  // superposition path in children 4+; AXIOM / ORIENT / SIMPLIFY
  // entries have arity 4 and we emit pos_len 0 for them.
  // TRACE_NORM_STEP entries (atp_trace_push_norm_step) layer two
  // extra NUMs after pos[] -- side (0 / 1) and fwd (0 / 1) -- so the
  // WL extractor can re-emit the SubstitutionLemma's Side and
  // Orientation without re-deriving them.
  for (u32 i = 0; i < n_trace; i++) {
    Term e      = atp->trace[i];
    u32  reason = term_ext(e);
    u32  arity  = term_ctr_n(e);
    u32  pos_len = (arity > 5u) ? (u32)term_val(term_ctr_at(e, 4)) : 0u;
    odata[w++] = (int64_t)reason;                            // reason
    odata[w++] = (int64_t)term_val(term_ctr_at(e, 0));       // parent_a
    odata[w++] = (int64_t)term_val(term_ctr_at(e, 1));       // parent_b / rule_idx
    odata[w++] = (int64_t)term_ctr_at(e, 2);                 // lhs Term
    odata[w++] = (int64_t)term_ctr_at(e, 3);                 // rhs Term
    odata[w++] = (int64_t)pos_len;                           // pos_len
    for (u32 k = 0; k < pos_len; k++) {
      odata[w++] = (int64_t)term_val(term_ctr_at(e, 5u + k));
    }
    if (reason == TRACE_NORM_STEP) {
      odata[w++] = (int64_t)term_val(term_ctr_at(e, 5u + pos_len));      // side
      odata[w++] = (int64_t)term_val(term_ctr_at(e, 5u + pos_len + 1u)); // fwd
    }
  }
  // MAIN steps block.
  for (u32 i = 0; i < n_steps; i++) {
    const AtpProofStep *p = &proof[i];
    odata[w++] = (int64_t)p->side;
    odata[w++] = (int64_t)p->rule;
    odata[w++] = (int64_t)p->fwd;
    odata[w++] = (int64_t)p->pos_len;
    for (u8 k = 0; k < p->pos_len; k++) odata[w++] = (int64_t)p->pos[k];
    odata[w++] = (int64_t)p->before;
    odata[w++] = (int64_t)p->after;
  }
  // EXT rules block.
  for (u32 i = 0; i < ext_n_rules; i++) {
    odata[w++] = (int64_t)ext->lhs[i];
    odata[w++] = (int64_t)ext->rhs[i];
  }
  // EXT steps block.
  for (u32 i = 0; i < ext_n_steps; i++) {
    const AtpProofStep *p = &ext_proof[i];
    odata[w++] = (int64_t)p->side;
    odata[w++] = (int64_t)p->rule;
    odata[w++] = (int64_t)p->fwd;
    odata[w++] = (int64_t)p->pos_len;
    for (u8 k = 0; k < p->pos_len; k++) odata[w++] = (int64_t)p->pos[k];
    odata[w++] = (int64_t)p->before;
    odata[w++] = (int64_t)p->after;
  }
  // MNF steps block: same per-step layout as MAIN / EXT.  Side 0 is
  // the goal_lhs (GREEN) front chain, side 1 the goal_rhs (RED) chain;
  // both run from the goal side to the join term.
  for (u32 i = 0; i < mnf_n_steps; i++) {
    const AtpProofStep *p = &mnf_proof[i];
    odata[w++] = (int64_t)p->side;
    odata[w++] = (int64_t)p->rule;
    odata[w++] = (int64_t)p->fwd;
    odata[w++] = (int64_t)p->pos_len;
    for (u8 k = 0; k < p->pos_len; k++) odata[w++] = (int64_t)p->pos[k];
    odata[w++] = (int64_t)p->before;
    odata[w++] = (int64_t)p->after;
  }
  // Goal normal forms block: n_nf, then lhs_0, rhs_0, lhs_1, ...
  odata[w++] = (int64_t)n_nf;
  for (u32 i = 0; i < n_nf; i++) odata[w++] = (int64_t)nf[i];
  // Rule kinds block.
  for (u32 i = 0; i < n_rules; i++) {
    u8 dead = (u8)(atp->lhs[i] == 0 ||
                   (atp->r_dead != NULL && atp->r_dead[i]));
    odata[w++] = dead ? -1 : (int64_t)(atp->r_orient[i] != 0);
  }

  ATP_PHASE_MARK("wire-encode");
#undef ATP_PHASE_MARK

  g_rp_ext = NULL;
  if (ext != NULL) thvm_atp_free(ext);
  // Exit probe (THVM_ATP_RECYCLE_DEBUG): the successful-return shape.
  // Pairs with the [atp-gcstate] entry line so a WL-side $Failed can be
  // discriminated from a C-side non-PROVED status on stderr alone.
  if (atp_rp_dbg()) {
    fprintf(stderr,
            "[atp-rp-exit] status=%d step=%u n_rules=%u n_steps=%u "
            "ext_n_rules=%u ext_n_steps=%u mnf_n_steps=%u n_cps=%u "
            "HEAP_NEXT=%llu from_start=%llu\n",
            (int)st, atp->step, n_rules, n_steps, ext_n_rules, ext_n_steps,
            mnf_n_steps, atp->n_cps, (unsigned long long)HEAP_NEXT,
            (unsigned long long)(gc_enabled() ? gc_from_start() : 0));
    fflush(stderr);
  }
  atp->gc_extra_roots   = NULL;
  atp->n_gc_extra_roots = 0u;
  g_rp_wire = NULL;
  free(wire_live);
  g_rp_atp = NULL;
  if (next_keep == 0 || !atp_sys_keep(atp, next_keep)) thvm_atp_free(atp);
  MArgument_setMNumericArray(res, out);
  thvm_heap_exhaust_jmp = NULL;
  return LIBRARY_NO_ERROR;
}

// === multi-witness ATP runner ================================
//
// Saturates first (no goal set, so no early exit on goal_check),
// then enumerates witnesses by `thvm_atp_narrow_all` on the original
// (goal_lhs, goal_rhs).  Returns one binding row per witness for
// every requested witness_id.
//
// Inputs:
//   args[0] = packed_terms NumericArray (Int64), same layout as
//             thvm_wl_atp_run_existential.
//   args[1] = max_steps     (mint).
//   args[2] = max_label     (mint).
//   args[3] = witness_ids   MTensor (Integer rank-1).
//   args[4] = max_depth     (mint).
//   args[5] = max_witnesses (mint).
//
// Output: Int64 NumericArray of length 5 + max_witnesses * n_witness:
//   [status, n_rules, n_trace, n_cps, n_witnesses_found,
//    w_0_id_0, w_0_id_1, ..., w_(max_witnesses-1)_id_(n-1)].
// Unused slots in the witnesses block are zero-padded.
EXTERN_C DLLEXPORT int thvm_wl_atp_run_all_witnesses(
    WolframLibraryData libData, mint argc,
    MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na    = MArgument_getMNumericArray(args[0]);
  mint max_steps      = MArgument_getInteger(args[1]);
  mint max_label      = MArgument_getInteger(args[2]);
  MTensor witness_t   = MArgument_getMTensor(args[3]);
  mint max_depth      = MArgument_getInteger(args[4]);
  mint max_witnesses  = MArgument_getInteger(args[5]);

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);

  // Witness enumeration narrows ONE conjecture pair: n_goals must be 1.
  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire) || wire.n_goals != 1u) {
    return LIBRARY_FUNCTION_ERROR;
  }

  mint n_witness          = libData->MTensor_getFlattenedLength(witness_t);
  const mint *witness_ids = libData->MTensor_getIntegerData(witness_t);

  if ((u32)max_label >= ATP_WL_CFG_MAX_LABELS) return LIBRARY_FUNCTION_ERROR;
  if (max_witnesses <= 0 || max_witnesses > 64) return LIBRARY_FUNCTION_ERROR;

  static u32 wl_weights3[ATP_WL_CFG_MAX_LABELS];
  static u32 wl_precedence3[ATP_WL_CFG_MAX_LABELS];
  for (u32 i = 0; i < (u32)max_label + 1; i++) {
    wl_weights3[i] = 1;
    wl_precedence3[i] = i + 1;
  }
  static KboConfig wl_kbo3;
  wl_kbo3.weights    = wl_weights3;
  wl_kbo3.precedence = wl_precedence3;
  wl_kbo3.n_labels   = (u32)max_label + 1;
  wl_kbo3.var_weight = 1;

  AtpState *atp = thvm_atp_init(&wl_kbo3, (u32)max_steps);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;

  if (!atp_wire_install_axioms(atp, &wire)) {
    thvm_atp_free(atp);
    return LIBRARY_FUNCTION_ERROR;
  }
  Term goal_lhs = atp_wire_goal_lhs(&wire, 0);
  Term goal_rhs = atp_wire_goal_rhs(&wire, 0);

  // Saturate first with no goal set so thvm_atp_run does not
  // early-exit via goal_check; then enumerate witnesses against the
  // resulting rule set.
  AtpStatus st = thvm_atp_run(atp);

  RewriteSubst witnesses[64] = {{{0}}};
  u32 n_found = thvm_atp_narrow_all(atp, goal_lhs, goal_rhs,
                                    (u32)max_depth, (u32)max_witnesses,
                                    witnesses);

  // Pack stats + witness rows.
  mint n_witness_slots = max_witnesses * n_witness;
  mint dims[1] = {5 + n_witness_slots};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *odata = (int64_t *)naf->MNumericArray_getData(out);
  odata[0] = (int64_t)st;
  odata[1] = (int64_t)atp->n_rules;
  odata[2] = (int64_t)atp->n_trace;
  odata[3] = (int64_t)atp->n_cps;
  odata[4] = (int64_t)n_found;
  for (mint w = 0; w < max_witnesses; w++) {
    for (mint k = 0; k < n_witness; k++) {
      Term wt = ((u32)w < n_found)
        ? witnesses[w].bindings[(u32)witness_ids[k]]
        : (Term)0;
      odata[5 + w * n_witness + k] = (int64_t)wt;
    }
  }

  thvm_atp_free(atp);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// === 9.2: file-driven ATP runner ===================================
//
// Parses a Waldmeister .pr spec via wald_parse_file, builds the
// KBO/LPO config from the parsed precedences, runs the saturator,
// and returns [status, n_rules, n_trace, n_cps].
//
// EXISTS sections are honoured: the run uses set_goal_existential
// so the narrow path engages.  v0 does not surface witness bindings
// (witness names live in the spec's variable table; mapping back to
// WL symbols would duplicate WL-side encoder state).  Callers that
// need witnesses keep using the expression form of TATP[].
//
// Inputs:
//   args[0] = path      (UTF8String).
//   args[1] = max_steps (Integer).
// Output: Int64 NumericArray of length 4 -- [status, n_rules,
// n_trace, n_cps].  status == ATP_RUNNING (0) signals a parse
// failure.
EXTERN_C DLLEXPORT int thvm_wl_atp_run_file(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)argc;
  char *path     = MArgument_getUTF8String(args[0]);
  mint  max_step = MArgument_getInteger(args[1]);

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;

  AtpStatus st_out  = ATP_RUNNING;
  u32       n_rules = 0, n_trace = 0, n_cps = 0;

  WaldSpec *spec = wald_init();
  if (spec != NULL && path != NULL) {
    WaldErr e = wald_parse_file(path, spec);
    if (e == WALD_OK) {
      static u32 weights_f[ATP_WL_CFG_MAX_LABELS];
      static u32 prec_f[ATP_WL_CFG_MAX_LABELS];
      for (u32 i = 0; i < ATP_WL_CFG_MAX_LABELS; i++) {
        weights_f[i] = 0; prec_f[i] = 0;
      }
      u32 max_label = 0;
      for (u32 i = 0; i < spec->n_symbols; i++) {
        if (spec->symbols[i].label > max_label) {
          max_label = spec->symbols[i].label;
        }
      }
      if (max_label < ATP_WL_CFG_MAX_LABELS) {
        for (u32 i = 0; i < spec->n_symbols; i++) {
          weights_f[spec->symbols[i].label] = 1;
          prec_f[spec->symbols[i].label]    =
            spec->symbols[i].prec_rank + 1;
        }
        static KboConfig cfg_f;
        cfg_f.weights    = weights_f;
        cfg_f.precedence = prec_f;
        cfg_f.n_labels   = max_label + 1;
        cfg_f.var_weight = 1;

        static LpoConfig lpo_cfg_f;
        lpo_cfg_f.precedence = prec_f;
        lpo_cfg_f.n_labels   = max_label + 1;

        AtpState *atp = thvm_atp_init(&cfg_f, (u32)max_step);
        if (atp != NULL) {
          if (spec->ordering_kind == WALD_ORDER_LPO) {
            thvm_atp_set_lpo(atp, &lpo_cfg_f);
          }
          for (u32 i = 0; i < spec->n_eqns; i++) {
            thvm_atp_add_equation(atp, spec->eqn_lhs[i], spec->eqn_rhs[i]);
          }
          if (spec->n_existential > 0) {
            thvm_atp_set_goal_existential(atp, spec->goal_lhs,
                                               spec->goal_rhs);
          } else {
            thvm_atp_set_goal(atp, spec->goal_lhs, spec->goal_rhs);
          }
          st_out  = thvm_atp_run(atp);
          n_rules = atp->n_rules;
          n_trace = atp->n_trace;
          n_cps   = atp->n_cps;
          thvm_atp_free(atp);
        }
      }
    }
  }
  if (spec != NULL) wald_free(spec);
  if (path != NULL) libData->UTF8String_disown(path);

  mint dims[1] = {4};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *odata = (int64_t *)naf->MNumericArray_getData(out);
  odata[0] = (int64_t)st_out;
  odata[1] = (int64_t)n_rules;
  odata[2] = (int64_t)n_trace;
  odata[3] = (int64_t)n_cps;
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// === ground QF_UF decider via src/cc congruence closure ==========
//
// Decides a ground quantifier-free uninterpreted-equality problem
// through the module's own congruence-closure engine (src/cc/_.c),
// the C twin of the WL prototype TSatEUF.  Returns 1 (SAT) / 0
// (UNSAT) so the WL FindFiniteModels "C" Method can prune partial
// operation tables exactly like its "CongruenceClosure" Method.
//
// Inputs (all Integer MTensors, rank-1 / flat):
//   args[0] = terms   : the distinct subterms in topological order
//                       (args precede the application that uses
//                       them).  A flat record stream where term id
//                       t (0-based, assigned in stream order) is
//                       [tag, sym, nargs, arg0 .. arg_{nargs-1}]:
//                         tag 0 -> atom, sym is the atom label;
//                         tag 1 -> application, sym is the fn label
//                                  and the nargs trailing entries
//                                  are the (already-built) child
//                                  term ids.
//   args[1] = eqPairs : flat even-length list a0,b0,a1,b1,.. of
//                       asserted-equal term-id pairs.
//   args[2] = nePairs : flat even-length list of asserted-unequal
//                       term-id pairs.
//
// Output: Integer 1 (CC_SAT) / 0 (CC_UNSAT).
// === incremental congruence-closure handle table ====================
//
// A persistent CcState exposed to WL by an integer handle so a whole
// finite-model search shares ONE engine: intern atoms/apps once, then
// push / assert / check / pop per backtracking node instead of
// re-deciding the entire problem at every cell.  Handles index a small
// grow-on-demand table; thvm_cc_free_handle nulls a slot for reuse.
static CcState **g_cc_handles = NULL;
static u32        g_cc_handle_cap = 0;

static int cc_handle_alloc(CcState *s) {
  u32 i = 0;
  for (; i < g_cc_handle_cap; i++) {
    if (g_cc_handles[i] == NULL) break;
  }
  if (i == g_cc_handle_cap) {
    u32 cap = g_cc_handle_cap ? g_cc_handle_cap * 2u : 8u;
    g_cc_handles = (CcState **)realloc(g_cc_handles, cap * sizeof(CcState *));
    for (u32 j = g_cc_handle_cap; j < cap; j++) g_cc_handles[j] = NULL;
    g_cc_handle_cap = cap;
  }
  g_cc_handles[i] = s;
  return (int)i;
}

static CcState *cc_handle_get(mint h) {
  if (h < 0 || (u32)h >= g_cc_handle_cap) return NULL;
  return g_cc_handles[h];
}

// thvm_cc_new[] -> handle (Integer).
EXTERN_C DLLEXPORT int thvm_cc_new(WolframLibraryData libData, mint argc,
                                   MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  CcState *s = cc_init();
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  MArgument_setInteger(res, (mint)cc_handle_alloc(s));
  return LIBRARY_NO_ERROR;
}

// thvm_cc_free_handle[handle] -> 0.
EXTERN_C DLLEXPORT int thvm_cc_free_handle(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)libData; (void)argc;
  mint h = MArgument_getInteger(args[0]);
  CcState *s = cc_handle_get(h);
  if (s != NULL) { cc_free(s); g_cc_handles[h] = NULL; }
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// thvm_cc_intern_atom[handle, atomId] -> node (Integer).
EXTERN_C DLLEXPORT int thvm_cc_intern_atom(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  MArgument_setInteger(res, (mint)cc_atom(s, (u32)MArgument_getInteger(args[1])));
  return LIBRARY_NO_ERROR;
}

// thvm_cc_intern_app[handle, fnId, argNodes (Integer,1)] -> node.
EXTERN_C DLLEXPORT int thvm_cc_intern_app(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  mint fn_id   = MArgument_getInteger(args[1]);
  MTensor at   = MArgument_getMTensor(args[2]);
  mint n       = libData->MTensor_getFlattenedLength(at);
  const mint *d = libData->MTensor_getIntegerData(at);
  if ((u32)n > REWRITE_MAX_ARITY) return LIBRARY_FUNCTION_ERROR;
  u32 argbuf[REWRITE_MAX_ARITY];
  for (mint i = 0; i < n; i++) argbuf[i] = (u32)d[i];
  MArgument_setInteger(res, (mint)cc_app(s, (u32)fn_id, argbuf, (u32)n));
  return LIBRARY_NO_ERROR;
}

// thvm_cc_push[handle] -> mark (Integer).
EXTERN_C DLLEXPORT int thvm_cc_push(WolframLibraryData libData, mint argc,
                                    MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  MArgument_setInteger(res, (mint)cc_push(s));
  return LIBRARY_NO_ERROR;
}

// thvm_cc_pop[handle, mark] -> 0.
EXTERN_C DLLEXPORT int thvm_cc_pop(WolframLibraryData libData, mint argc,
                                   MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  cc_pop(s, (u32)MArgument_getInteger(args[1]));
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// thvm_cc_assert_eq[handle, a, b] -> 0.
EXTERN_C DLLEXPORT int thvm_cc_assert_eq(WolframLibraryData libData,
                                         mint argc, MArgument *args,
                                         MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  cc_assert_eq(s, (u32)MArgument_getInteger(args[1]),
                  (u32)MArgument_getInteger(args[2]));
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// thvm_cc_assert_ne[handle, a, b] -> 0.
EXTERN_C DLLEXPORT int thvm_cc_assert_ne(WolframLibraryData libData,
                                         mint argc, MArgument *args,
                                         MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  cc_assert_ne(s, (u32)MArgument_getInteger(args[1]),
                  (u32)MArgument_getInteger(args[2]));
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// thvm_cc_check[handle] -> 1 (SAT) / 0 (UNSAT).
EXTERN_C DLLEXPORT int thvm_cc_check(WolframLibraryData libData, mint argc,
                                     MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  CcState *s = cc_handle_get(MArgument_getInteger(args[0]));
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;
  MArgument_setInteger(res, cc_check(s) == CC_SAT ? 1 : 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_cc_decide(WolframLibraryData libData,
                                         mint argc, MArgument *args,
                                         MArgument res) {
  (void)argc;
  MTensor terms_t = MArgument_getMTensor(args[0]);
  MTensor eq_t    = MArgument_getMTensor(args[1]);
  MTensor ne_t    = MArgument_getMTensor(args[2]);

  mint terms_len = libData->MTensor_getFlattenedLength(terms_t);
  mint eq_len    = libData->MTensor_getFlattenedLength(eq_t);
  mint ne_len    = libData->MTensor_getFlattenedLength(ne_t);
  const mint *td = libData->MTensor_getIntegerData(terms_t);
  const mint *ed = libData->MTensor_getIntegerData(eq_t);
  const mint *nd = libData->MTensor_getIntegerData(ne_t);

  CcState *s = cc_init();
  if (s == NULL) return LIBRARY_FUNCTION_ERROR;

  // Map term id (stream order) -> cc node id.
  u32  node_stack[REWRITE_MAX_ARITY];
  u32 *node = (u32 *)malloc(sizeof(u32) * (size_t)(terms_len + 1));
  if (node == NULL) { cc_free(s); return LIBRARY_FUNCTION_ERROR; }
  u32  n_terms = 0;

  mint i = 0;
  while (i + 3 <= terms_len) {
    mint tag   = td[i];
    mint sym   = td[i + 1];
    mint nargs = td[i + 2];
    i += 3;
    if (tag == 0) {
      node[n_terms] = cc_atom(s, (u32)sym);
    } else {
      if ((u32)nargs > REWRITE_MAX_ARITY || i + nargs > terms_len) {
        free(node); cc_free(s); return LIBRARY_FUNCTION_ERROR;
      }
      for (mint a = 0; a < nargs; a++) node_stack[a] = node[td[i + a]];
      node[n_terms] = cc_app(s, (u32)sym, node_stack, (u32)nargs);
      i += nargs;
    }
    n_terms++;
  }

  for (mint p = 0; p + 2 <= eq_len; p += 2) {
    cc_assert_eq(s, node[ed[p]], node[ed[p + 1]]);
  }
  for (mint p = 0; p + 2 <= ne_len; p += 2) {
    cc_assert_ne(s, node[nd[p]], node[nd[p + 1]]);
  }

  CcResult r = cc_check(s);
  free(node);
  cc_free(s);
  MArgument_setInteger(res, r == CC_SAT ? 1 : 0);
  return LIBRARY_NO_ERROR;
}

// === finite-model "ExpressionPruneC" enumeration =====================
//
// thvm_wl_ffmep_solve marshals the WL-built clause DB into FfmepDb and
// returns the per-operator model index lists.  Inputs (all Integer
// MTensors / scalars), matching epClauseDB's emitted arrays:
//   args[0] = opSize   (Integer,1) : per-operator table size k^arity
//                                    (operator order), length nops.
//   args[1] = litFlat  (Integer,1) : every literal-int (cell*k + value),
//                                    contiguous per clause.
//   args[2] = clauseOff(Integer,1) : [nclauses+1] offsets into litFlat.
//   args[3] = setOff   (Integer,1) : [nsets+1] offsets into setClause.
//   args[4] = setClause(Integer,1) : clause ids grouped per clause-set.
//   args[5] = k        (Integer)   : domain size.
//   args[6] = maxItems (Integer)   : solution-tuple cap; -1 == Infinity.
// Output: Integer MTensor, nmodels x nops (row-major), one row per model
// (per-operator FromDigits index, operator order).  WL Union-sorts +
// applies the shared Take[UpTo[MaxItems]] tail.
EXTERN_C DLLEXPORT int thvm_wl_ffmep_solve(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)argc;
  MTensor opsize_t   = MArgument_getMTensor(args[0]);
  MTensor lit_t      = MArgument_getMTensor(args[1]);
  MTensor clauseoff_t= MArgument_getMTensor(args[2]);
  MTensor setoff_t   = MArgument_getMTensor(args[3]);
  MTensor setcl_t    = MArgument_getMTensor(args[4]);
  mint    k          = MArgument_getInteger(args[5]);
  mint    max_items  = MArgument_getInteger(args[6]);

  mint nops      = libData->MTensor_getFlattenedLength(opsize_t);
  mint nlit      = libData->MTensor_getFlattenedLength(lit_t);
  mint nclauseo  = libData->MTensor_getFlattenedLength(clauseoff_t);
  mint nseto     = libData->MTensor_getFlattenedLength(setoff_t);
  mint nsetcl    = libData->MTensor_getFlattenedLength(setcl_t);
  const mint *opsize_d = libData->MTensor_getIntegerData(opsize_t);
  const mint *lit_d    = libData->MTensor_getIntegerData(lit_t);
  const mint *clo_d    = libData->MTensor_getIntegerData(clauseoff_t);
  const mint *seto_d   = libData->MTensor_getIntegerData(setoff_t);
  const mint *setcl_d  = libData->MTensor_getIntegerData(setcl_t);

  // Build op_off (cumulative) + op_size from the WL opSize array.
  u32 *op_off  = (u32 *)malloc((size_t)(nops + 1) * sizeof(u32));
  u32 *op_size = (u32 *)malloc((size_t)(nops ? nops : 1) * sizeof(u32));
  i64 *lit     = (i64 *)malloc((size_t)(nlit ? nlit : 1) * sizeof(i64));
  u32 *clo     = (u32 *)malloc((size_t)(nclauseo ? nclauseo : 1) * sizeof(u32));
  u32 *seto    = (u32 *)malloc((size_t)(nseto ? nseto : 1) * sizeof(u32));
  u32 *setcl   = (u32 *)malloc((size_t)(nsetcl ? nsetcl : 1) * sizeof(u32));
  if (!op_off || !op_size || !lit || !clo || !seto || !setcl) {
    free(op_off); free(op_size); free(lit); free(clo); free(seto); free(setcl);
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 acc = 0;
  for (mint i = 0; i < nops; i++) {
    op_off[i]  = acc;
    op_size[i] = (u32)opsize_d[i];
    acc       += (u32)opsize_d[i];
  }
  op_off[nops] = acc;
  for (mint i = 0; i < nlit;     i++) lit[i]   = (i64)lit_d[i];
  for (mint i = 0; i < nclauseo; i++) clo[i]   = (u32)clo_d[i];
  for (mint i = 0; i < nseto;    i++) seto[i]  = (u32)seto_d[i];
  for (mint i = 0; i < nsetcl;   i++) setcl[i] = (u32)setcl_d[i];

  FfmepDb db;
  memset(&db, 0, sizeof(db));
  db.k          = (u32)k;
  db.ncells     = acc;
  db.nops       = (u32)nops;
  db.op_off     = op_off;
  db.op_size    = op_size;
  db.lit        = lit;
  db.clause_off = clo;
  db.nsets      = (nseto > 0) ? (u32)(nseto - 1) : 0u;
  db.set_off    = seto;
  db.set_clause = setcl;

  u32 nmodels = 0;
  i64 *models = ffmep_solve(&db, (i64)max_items, &nmodels);

  free(op_off); free(op_size); free(lit); free(clo); free(seto); free(setcl);
  if (models == NULL && nmodels != 0) return LIBRARY_FUNCTION_ERROR;

  MTensor out;
  mint dims[2] = { (mint)nmodels, nops };
  int err = libData->MTensor_new(MType_Integer, 2, dims, &out);
  if (err != LIBRARY_NO_ERROR) { free(models); return err; }
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint i = 0; i < (mint)nmodels * nops; i++) dst[i] = (mint)models[i];
  free(models);
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// === ENIGMA Tier 2: anonymised CP hypergraph export ==================
//
// Bridges thvm_atp_cp_graph (src/atp/_.c) to WL.  Builds the purely
// structural typed graph for the critical pair (lhs, rhs) and ships it
// as ONE self-describing f64 NumericArray the WL side unpacks:
//
//   [0] ok        (1 success / 0 overflow-or-failure)
//   [1] n_nodes
//   [2] n_edges
//   [3] feat_dim  (= ATP_CPG_FEAT_DIM)
//   then  node_type[n_nodes]                       (n_nodes f64)
//   then  node_feat[n_nodes * feat_dim] row-major  (n_nodes*feat_dim f64)
//   then  edge_src[n_edges]                         (n_edges f64)
//   then  edge_dst[n_edges]                         (n_edges f64)
//   then  edge_type[n_edges]                        (n_edges f64)
//
// On overflow / failure the header is [0, 0, 0, feat_dim] with no body,
// so the WL caller can fall back to the Tier-1 feature vector.  Node
// features are PURELY STRUCTURAL (kind / arity / occurrence count); the
// concrete symbol labels and variable ids never reach WL.
//
// Inputs:
//   args[0] = lhs Term (mint, packed Term value).
//   args[1] = rhs Term (mint, packed Term value).
//
// The graph is large (~78 KB) so it is malloc'd rather than stacked.
EXTERN_C DLLEXPORT int thvm_wl_atp_cp_graph(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)argc;
  Term lhs = (Term)MArgument_getInteger(args[0]);
  Term rhs = (Term)MArgument_getInteger(args[1]);

  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;

  AtpCpGraph *g = (AtpCpGraph *)malloc(sizeof(AtpCpGraph));
  if (g == NULL) return LIBRARY_FUNCTION_ERROR;

  // No engine state at this WL seam: build the purely structural /
  // anonymised graph (the goal-relevance columns stay 0).
  int ok = thvm_atp_cp_graph(NULL, lhs, rhs, g);

  // On overflow / failure ship just the 4-int header so WL falls back.
  u32 n_nodes = ok ? g->n_nodes : 0u;
  u32 n_edges = ok ? g->n_edges : 0u;
  mint total  = 4
              + (mint)n_nodes                         // node_type
              + (mint)n_nodes * (mint)ATP_CPG_FEAT_DIM // node_feat
              + (mint)n_edges * 3                      // src/dst/type
              + (mint)n_nodes;                         // node_label

  MNumericArray out;
  mint dims[1] = { total };
  if (naf->MNumericArray_new(MNumericArray_Type_Real64, 1, dims, &out)
        != 0) {
    free(g);
    return LIBRARY_FUNCTION_ERROR;
  }
  double *o = (double *)naf->MNumericArray_getData(out);
  mint at = 0;
  o[at++] = (double)(ok ? 1 : 0);
  o[at++] = (double)n_nodes;
  o[at++] = (double)n_edges;
  o[at++] = (double)ATP_CPG_FEAT_DIM;
  for (u32 i = 0; i < n_nodes; i++) o[at++] = (double)g->node_type[i];
  for (u32 i = 0; i < n_nodes * ATP_CPG_FEAT_DIM; i++)
    o[at++] = (double)g->node_feat[i];
  for (u32 i = 0; i < n_edges; i++) o[at++] = (double)g->edge_src[i];
  for (u32 i = 0; i < n_edges; i++) o[at++] = (double)g->edge_dst[i];
  for (u32 i = 0; i < n_edges; i++) o[at++] = (double)g->edge_type[i];
  // Concrete symbol identity per node (the un-anonymised reconstruction
  // key), tail of the array so older decoders that stop after edge_type
  // are unaffected.
  for (u32 i = 0; i < n_nodes; i++) o[at++] = (double)g->node_label[i];

  free(g);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// === Waldmeister loader canonicalization (SpezNormierung) ===========
//
// thvm's analog of WM's spec loader running SN_SpezifikationAuswerten
// BEFORE completion: given the packed problem (the same wire
// thvm_wl_atp_run_proof takes), compute the canonical intake
// permutation + per-axiom LR swap flags via thvm_atp_wm_intake_order
// (src/atp/wm_intake.c -- the SAME comparators the engine-level
// intake hook uses).  The TFindProof encoder applies the permutation
// so the trace, proof lift, and rendered ProofObject present axioms
// in WM's order -- matching FindEquationalProof / the external
// Method -> "WaldmeisterProcess" protocol.
//
//   args[0] = packed problem NumericArray (Int64, atp wire layout).
//
// Output: Int64 NumericArray [n_ax, order_0..order_{n-1},
// swap_0..swap_{n-1}] with order values 0-based.
EXTERN_C DLLEXPORT int thvm_wl_atp_wm_intake_order(WolframLibraryData libData,
                                                   mint argc, MArgument *args,
                                                   MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);

  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire)) return LIBRARY_FUNCTION_ERROR;

  u32 n = wire.n_ax;
  Term *ls    = (Term *)malloc((size_t)(n ? n : 1u) * sizeof(Term));
  Term *rs    = (Term *)malloc((size_t)(n ? n : 1u) * sizeof(Term));
  Term *gls   = (Term *)malloc((size_t)(wire.n_goals ? wire.n_goals : 1u) * sizeof(Term));
  Term *grs   = (Term *)malloc((size_t)(wire.n_goals ? wire.n_goals : 1u) * sizeof(Term));
  u32  *order = (u32 *)malloc((size_t)(n ? n : 1u) * sizeof(u32));
  u8   *swaps = (u8 *)malloc((size_t)(n ? n : 1u) * sizeof(u8));
  if (ls == NULL || rs == NULL || gls == NULL || grs == NULL
      || order == NULL || swaps == NULL) {
    free(ls); free(rs); free(gls); free(grs); free(order); free(swaps);
    return LIBRARY_FUNCTION_ERROR;
  }
  for (u32 i = 0; i < n; i++) {
    ls[i] = atp_wire_ax_lhs(&wire, i);
    rs[i] = atp_wire_ax_rhs(&wire, i);
  }
  u32 n_goals = 0u;
  for (u32 g = 0; g < wire.n_goals; g++) {
    Term gl = atp_wire_goal_lhs(&wire, g);
    Term gr = atp_wire_goal_rhs(&wire, g);
    if (gl == 0u && gr == 0u) continue;   // (0, 0) = completion-mode filler
    gls[n_goals] = gl;
    grs[n_goals] = gr;
    n_goals++;
  }
  for (u32 i = 0; i < n; i++) { order[i] = i; swaps[i] = 0u; }
  if (n > 0u) {
    thvm_atp_wm_intake_order(ls, rs, n, gls, grs, n_goals, order, swaps);
  }

  MNumericArray out;
  mint dims[1] = { 1 + 2 * (mint)n };
  if (naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out) != 0) {
    free(ls); free(rs); free(gls); free(grs); free(order); free(swaps);
    return LIBRARY_FUNCTION_ERROR;
  }
  int64_t *o = (int64_t *)naf->MNumericArray_getData(out);
  mint at = 0;
  o[at++] = (int64_t)n;
  for (u32 i = 0; i < n; i++) o[at++] = (int64_t)order[i];
  for (u32 i = 0; i < n; i++) o[at++] = (int64_t)swaps[i];

  free(ls); free(rs); free(gls); free(grs); free(order); free(swaps);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// === ENIGMA Tier 2: persistent step-wise proof handle (GNN re-rank) ===
//
// thvm_wl_atp_run_proof runs the saturation atomically (init -> run ->
// free in one call).  These expose a PERSISTENT AtpState across
// LibraryLink calls so a WL driver can step the loop, pull the queued
// CPs, score them with the GNN, and push re-ranked priorities back
// (thvm_atp_set_cp_pri_by_seq) -- the amortised-eval-server loop.  The
// handle is the AtpState pointer returned as an Integer.  ONE proof at a
// time: the config arrays below are file-static, valid until the next
// _init (the re-rank measure runs proofs sequentially).  This path
// measures status + step count, not the proof chain, so record-norm is
// off and no proof-object reconstruction is wired here.

EXTERN_C DLLEXPORT int thvm_wl_atp_proof_init(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint max_steps = MArgument_getInteger(args[1]);
  mint max_label = MArgument_getInteger(args[2]);
  mint cp_weight = MArgument_getInteger(args[3]);
  mint ordering  = MArgument_getInteger(args[4]);
  mint auto_prec = MArgument_getInteger(args[5]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  if (naf->MNumericArray_getType(na) != MNumericArray_Type_Bit64) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint flat_len = naf->MNumericArray_getFlattenedLength(na);
  const int64_t *data = (const int64_t *)naf->MNumericArray_getData(na);
  AtpWire wire;
  if (!atp_wire_parse(data, flat_len, &wire)) return LIBRARY_FUNCTION_ERROR;
  u32 n_ax = wire.n_ax;
  if ((u32)max_label >= ATP_WL_CFG_MAX_LABELS) return LIBRARY_FUNCTION_ERROR;
  static u32 rr_weights[ATP_WL_CFG_MAX_LABELS];
  static u32 rr_prec[ATP_WL_CFG_MAX_LABELS];
  for (u32 i = 0; i < (u32)max_label + 1; i++) {
    rr_weights[i] = 1;
    rr_prec[i]    = i + 1;
  }
  if (auto_prec != 0) {
    static Term ax_lhs[ATP_WL_CFG_MAX_LABELS];
    static Term ax_rhs[ATP_WL_CFG_MAX_LABELS];
    u32 m = n_ax < ATP_WL_CFG_MAX_LABELS ? n_ax : ATP_WL_CFG_MAX_LABELS;
    for (u32 i = 0; i < m; i++) {
      ax_lhs[i] = atp_wire_ax_lhs(&wire, i);
      ax_rhs[i] = atp_wire_ax_rhs(&wire, i);
    }
    atp_auto_precedence(ax_lhs, ax_rhs, m, (u32)max_label + 1, rr_prec);
  }
  static KboConfig rr_kbo;
  rr_kbo.weights = rr_weights;
  rr_kbo.precedence = rr_prec;
  rr_kbo.n_labels = (u32)max_label + 1;
  rr_kbo.var_weight = 1;
  AtpState *atp = thvm_atp_init(&rr_kbo, (u32)max_steps);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;
  // Memory leash: the reranked path sets NO weight bound (see the note
  // below -- AutoMaxWeight exploded the queue on easy goals), so a runaway
  // guided saturation could balloon C memory past the host limit.  Hard-cap
  // the live CP queue: 200k CPs bounds the queue arrays + packed strings to
  // a few hundred MB; the periodic FIFO/priority selection still fires over
  // the kept CPs (lossy, but a memory bound is the point).
  thvm_atp_set_max_cp_queue(atp, 200000u);
  static LpoConfig rr_lpo;
  if (ordering == 1) {
    rr_lpo.precedence = rr_prec;
    rr_lpo.n_labels = (u32)max_label + 1;
    thvm_atp_set_lpo(atp, &rr_lpo);
  }
  if (cp_weight >= 0) thvm_atp_set_cp_weight_mode(atp, (u32)cp_weight);
  // Lean base config (KBO/LPO + cp_weight + auto-precedence), matching
  // the fast structure-recognized completion path; the re-rank overrides
  // selection order via thvm_atp_set_cp_pri_by_seq between chunks.
  // Record-norm off: this path measures status, not the proof chain.
  // (UnfailingCP / AutoMaxWeight / RHSInterreduce intentionally NOT set
  // here -- they exploded the queue on easy orientable goals; add per
  // problem-class once the re-rank latency is addressed.)
  thvm_atp_set_record_norm_steps(atp, 0u);
  // No error-out on a rejected equation: this measurement path
  // tolerates skipped adds.
  for (u32 i = 0; i < n_ax; i++) {
    Term lhs = atp_wire_ax_lhs(&wire, i);
    Term rhs = atp_wire_ax_rhs(&wire, i);
    if (atp_wire_ax_flag(&wire, i) == 1) {
      thvm_atp_install_oriented_rule(atp, lhs, rhs);
    } else {
      thvm_atp_add_equation(atp, lhs, rhs);
    }
  }
  atp_wire_install_goals(atp, &wire);
  MArgument_setInteger(res, (mint)(intptr_t)atp);
  return LIBRARY_NO_ERROR;
}

// Run up to k saturation steps; return the AtpStatus code (stops early
// on a terminal status).
EXTERN_C DLLEXPORT int thvm_wl_atp_proof_step(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)libData; (void)argc;
  AtpState *atp = (AtpState *)(intptr_t)MArgument_getInteger(args[0]);
  mint k = MArgument_getInteger(args[1]);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;
  AtpStatus st = ATP_RUNNING;
  for (mint i = 0; i < k; i++) {
    st = thvm_atp_step(atp);
    if (st != ATP_RUNNING) break;
  }
  MArgument_setInteger(res, (mint)st);
  return LIBRARY_NO_ERROR;
}

// Pull the live queued CPs as a packed Int64 array
// [count, lhs_0, rhs_0, seq_0, lhs_1, ...].
EXTERN_C DLLEXPORT int thvm_wl_atp_proof_queued(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)argc;
  AtpState *atp = (AtpState *)(intptr_t)MArgument_getInteger(args[0]);
  mint cap = MArgument_getInteger(args[1]);
  if (atp == NULL || cap <= 0) return LIBRARY_FUNCTION_ERROR;
  Term *lhs = (Term *)malloc((size_t)cap * sizeof(Term));
  Term *rhs = (Term *)malloc((size_t)cap * sizeof(Term));
  u32  *seq = (u32 *)malloc((size_t)cap * sizeof(u32));
  if (lhs == NULL || rhs == NULL || seq == NULL) {
    free(lhs); free(rhs); free(seq);
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 cnt = thvm_atp_queued_cps(atp, lhs, rhs, seq, (u32)cap);
  const struct st_WolframNumericArrayLibrary_Functions *naf
    = libData->numericarrayLibraryFunctions;
  mint dims[1] = {1 + 3 * (mint)cnt};
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Bit64, 1, dims, &out);
  int64_t *o = (int64_t *)naf->MNumericArray_getData(out);
  o[0] = (int64_t)cnt;
  for (u32 i = 0; i < cnt; i++) {
    o[1 + 3 * i + 0] = (int64_t)lhs[i];
    o[1 + 3 * i + 1] = (int64_t)rhs[i];
    o[1 + 3 * i + 2] = (int64_t)seq[i];
  }
  free(lhs); free(rhs); free(seq);
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

// Push WL-computed priorities: args[1] seq (Int,1), args[2] pri (Int,1).
EXTERN_C DLLEXPORT int thvm_wl_atp_proof_setpri(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)argc;
  AtpState *atp = (AtpState *)(intptr_t)MArgument_getInteger(args[0]);
  MTensor seqT = MArgument_getMTensor(args[1]);
  MTensor priT = MArgument_getMTensor(args[2]);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;
  mint n = libData->MTensor_getFlattenedLength(seqT);
  if (libData->MTensor_getFlattenedLength(priT) != n) {
    return LIBRARY_FUNCTION_ERROR;
  }
  const mint *sd = libData->MTensor_getIntegerData(seqT);
  const mint *pd = libData->MTensor_getIntegerData(priT);
  u32 *seq = (u32 *)malloc((size_t)(n > 0 ? n : 1) * sizeof(u32));
  u32 *pri = (u32 *)malloc((size_t)(n > 0 ? n : 1) * sizeof(u32));
  if (seq == NULL || pri == NULL) { free(seq); free(pri); return LIBRARY_FUNCTION_ERROR; }
  for (mint i = 0; i < n; i++) { seq[i] = (u32)sd[i]; pri[i] = (u32)pd[i]; }
  thvm_atp_set_cp_pri_by_seq(atp, seq, pri, (u32)n);
  free(seq); free(pri);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Set the in-engine GNN re-rank period on a persistent proof handle.
// With this period > 0 AND a GNN model loaded (thvm_wl_atp_set_gnn_scorer),
// thvm_atp_step itself re-ranks the CP queue every `period` selections --
// the whole GCN forward runs in C on thvm's tensor runtime, so a driver
// can just step the handle in big chunks with NO WL round-trip between
// re-ranks.  args[1] = period (0 = off).
EXTERN_C DLLEXPORT int thvm_wl_atp_proof_set_gnn_period(WolframLibraryData libData,
                                                        mint argc, MArgument *args,
                                                        MArgument res) {
  (void)libData; (void)argc;
  AtpState *atp = (AtpState *)(intptr_t)MArgument_getInteger(args[0]);
  mint period   = MArgument_getInteger(args[1]);
  if (atp == NULL) return LIBRARY_FUNCTION_ERROR;
  thvm_atp_set_gnn_rerank_period(atp, period < 0 ? 0u : (u32)period);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_atp_proof_free(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)libData; (void)argc;
  AtpState *atp = (AtpState *)(intptr_t)MArgument_getInteger(args[0]);
  if (atp != NULL) thvm_atp_free(atp);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}
