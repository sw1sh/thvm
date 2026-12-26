#include <ctype.h>
#include <fcntl.h>
#include <stddef.h>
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

#include "../../../tools/atp_cli/embedded_alloc_on.h"
#include "../../../tools/atp_cli/tptp_include.c"
#include "../../../tools/atp_cli/tff_arity.c"
#include "../../../tools/atp_cli/tptp_ueq.c"
#include "../../../tools/atp_cli/equals_encode.c"
#include "../../../tools/atp_cli/def_unfold.c"
#include "../../../tools/atp_cli/curry.c"
#include "../../../tools/atp_cli/canon_input.c"
#include "../../../tools/atp_cli/fof_read.c"
#include "../../../tools/atp_cli/fof_prepass.c"
#include "../../../tools/atp_cli/provenance.c"
#include "../../../tools/atp_cli/vampire_pp.c"
#include "../../../tools/atp_cli/lemma_share.c"
#include "../../../tools/atp_cli/unit_demod.c"
#include "../../../tools/atp_cli/fof_split.c"
#include "../../../tools/atp_cli/proof_rewrite.c"
#include "../../../tools/atp_cli/completion_proof.c"
#include "../../../tools/atp_cli/embedded_completion.c"
#include "../../../tools/atp_cli/ifeq10.c"
#include "../../../tools/atp_cli/tff_arith.c"
#include "../../../tools/atp_cli/tff_erase.c"
#include "../../../tools/atp_cli/tff_fool.c"
#include "../../../tools/atp_cli/tff_ranges.c"
#include "../../../tools/atp_cli/tff_tf1.c"
#include "../../../tools/atp_cli/tff_poly.c"
#include "../../../tools/atp_cli/tff_valid.c"
#include "../../../tools/atp_cli/tff_cert.c"
#include "../../../tools/atp_cli/thf_read.c"
#include "../../../tools/atp_cli/thf_encode.c"
#include "../../../tools/atp_cli/fmb.c"
#include "../../../tools/atp_cli/linear_model.c"
#include "../../../tools/atp_cli/epr.c"
#include "../../../tools/atp_cli/herbrand.c"
#include "../../../tools/atp_cli/embedded_alloc_off.h"

#include "../../../tools/atp_cli/tptp_portfolio.c"

static int tptp_library_solve_mode(WolframLibraryData libData, MArgument *args,
                                   MArgument res, TptpSolveOptions options, u8 shorten) {
  char *text = MArgument_getUTF8String(args[0]);
  double seconds = MArgument_getReal(args[1]);
  if (atomic_flag_test_and_set(&g_tptp_busy)) {
    libData->UTF8String_disown(text);
    return LIBRARY_FUNCTION_ERROR;
  }

  g_tptp_lib = libData;
  g_tptp_shorten = shorten;
  g_tptp_aborted = 0;
  g_tptp_abort_tick = 0;
  size_t output_size = 0;
  char *output = tptp_solve_text("input", text, seconds, options, &output_size);
  g_tptp_shorten = TPTP_SHORTEN_INHERIT;
  g_tptp_lib = NULL;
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

static int tptp_library_solve(WolframLibraryData libData, MArgument *args,
                              MArgument res, TptpSolveOptions options) {
  return tptp_library_solve_mode(libData, args, res, options, TPTP_SHORTEN_INHERIT);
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
  AtpSineOptions sine = {(float)tol, (u32)depth, (u32)generality, 0u, 0u};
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
  u64  shorten     = ext_flags >> 2;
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
      awr_age < 0 || shorten > TPTP_SHORTEN_OFF ||
      awr_wt < 0 || (u64)awr_wt > UINT32_MAX ||
      (strategy == TPTP_STRATEGY_DEFAULT && (select >= 0 || avatar >= 0 ||
       (uflags & ~((15ull << 32) | (1ull << 37) | (63ull << 56))) != 0ull ||
       awr_age > 0 || awr_wt > 0 || (ext_flags & 1ull) != 0ull)) ||
      (strategy == TPTP_STRATEGY_GOAL_PREDICATES && (limit > 0 || tol != 0.0))) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 nm_bits = (u32)((uflags >> 56) & 63ull);
  int nm_val = (nm_bits == 0u) ? -1 : (nm_bits == 63u) ? 0 : (int)nm_bits;
  AtpSineOptions sine = {(float)tol, (u32)depth, (u32)generality,
                         (u8)((uflags & (1ull << 37)) != 0ull), 0u};
  FofOrder order = {(int)lpo, (int)precedence, (int)boost};
  // The portfolio tests for a null ordering. Packing a proof option alone
  // still supplies all three order arguments, each set to Automatic (-1).
  int has_order = lpo >= 0 || precedence >= 0 || boost >= 0;
  const int sos_modes[] = {0, FOF_SOS_DISABLED, FOF_SOS_ACTIVE_AXIOMS, FOF_SOS_ACTIVE_ALL, FOF_SOS_PASSIVE_AXIOMS};
  TptpSolveOptions options = {
    .relevance = {.mepo_limit = (u32)limit, .sine = tol != 0.0 ? &sine : NULL},
    .fsr = (int)fsr,
    .sos = sos_modes[sos + 1],
    .order = has_order ? &order : NULL,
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
  return tptp_library_solve_mode(libData, args, res, options, (u8)shorten);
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
  u64 mode_raw = (u64)MArgument_getInteger(args[3]);
  u64 shorten = mode_raw >> 32;
  u32 mode = (u32)mode_raw;
  mint other_weight = MArgument_getInteger(args[4]);
  mint lrs = MArgument_getInteger(args[5]);
  mint require_cone = MArgument_getInteger(args[6]);
  mint sine = MArgument_getInteger(args[7]);
  if (!isfinite(seconds) || seconds < 0.0 || steps <= 0 || (u64)steps > UINT32_MAX ||
      mode > 2u || shorten > TPTP_SHORTEN_OFF || other_weight < 2 || (u64)other_weight > UINT32_MAX ||
      (lrs != 0 && lrs != 1) || (require_cone != 0 && require_cone != 1) ||
      (sine != 0 && sine != 1)) {
    libData->UTF8String_disown(MArgument_getUTF8String(args[0]));
    return LIBRARY_FUNCTION_ERROR;
  }
  TptpCompletionOptions completion = {
    .steps = (u32)steps, .mode = (u8)mode, .other_weight = (u32)other_weight,
    .lrs = (u8)lrs, .require_cone = (u8)require_cone, .sine = (u8)sine,
  };
  return tptp_library_solve_mode(libData, args, res,
                                (TptpSolveOptions){.completion = &completion, .naming_threshold = -1},
                                (u8)shorten);
}
