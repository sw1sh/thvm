// thvmlink.c - Wolfram LibraryLink bridge for thvm.
//
// Single-TU build: includes the entire runtime via ../../../src/thvm.c
// (this file lives at wl/THVMLink/CSource/).  All exported functions are
// scalar-in / scalar-out (mint <-> Integer).  Higher-level constructors
// (TLam, TApp, TSup, TDup) are synthesized on the WL side from these
// primitives - keeps the C surface tiny.

#include "WolframLibrary.h"
#include "WolframNumericArrayLibrary.h"

// Tell prims_core.c not to emit the weak no-op default for
// thvm_pri_wl_invoke_returning - we provide the strong definition
// further down in this TU.
#define THVM_HAS_WL_BRIDGE 1
#ifndef _WIN32
#define THVM_TPTP_EMBEDDED 1
#include "../../../tools/atp_cli/embedded_alloc.c"
#endif
#include "../../../src/thvm.c"

// Cached libData so callbacks (e.g. NumericArray disown) can reach
// WolframLibrary functions without the original call context.  Set
// once by WolframLibrary_initialize; stable for the rest of the
// session.
static WolframLibraryData CACHED_LIB_DATA = NULL;

// Callback used when a tensor backed by a Shared NumericArray is
// released: disown the handle so WL can reclaim its memory.
static void release_numeric_array(void *handle) {
  if (!CACHED_LIB_DATA || !handle) return;
  CACHED_LIB_DATA->numericarrayLibraryFunctions->MNumericArray_disown((MNumericArray)handle);
}

// Manager for the "ExternPin" managed-library-expression family.  LibraryLink
// calls it with mode 0 when a handle is created and nonzero when the handle
// has no references left: that release drops the C-side pin.
static void extern_pin_manager(WolframLibraryData libData, mbool mode, mint id) {
  (void)libData;
  if (mode != 0) extern_pin_handle_drop((u64)id);
}

// === ceiling / heap-exhaust recovery (mirrors thvmlink_atp.c) ===
// THVM_WL_RECOVER(tag) at the top of a GPU/heap-touching LibraryLink entry arms
// a setjmp target: a thvm_fatal() raised anywhere inside (the THVM_MAX_LIVE_BYTES
// ceiling backstop in the Metal backend, or a heap_alloc exhaust) longjmps back
// here and the entry returns LIBRARY_FUNCTION_ERROR - the WolframKernel keeps
// running instead of being killed by exit(1) (the FLUX large-ImageSize OOM that
// crashed the user's kernel).  THVM_WL_DONE() disarms before a normal return so
// a later non-armed entry's exhaust can't longjmp into this entry's dead frame.
// Single-threaded inside a LibraryLink call, so the shared global hook is safe.
#define THVM_WL_RECOVER(tag)                                                   \
  static jmp_buf _thvm_jb_##tag;                                               \
  u32 const _thvm_s_pos_##tag = CURRENT_WNF_STATE != NULL ? WNF_S_POS : 0;     \
  thvm_heap_exhaust_jmp = &_thvm_jb_##tag;                                      \
  thvm_heap_exhausted = 0;                                                     \
  if (setjmp(_thvm_jb_##tag) != 0) {                                           \
    thvm_heap_exhaust_jmp = NULL;                                              \
    /* Q2: free the failed realize's in-progress buffers so an over-budget    \
       run doesn't leak across retries (28->45 GB / 20-min wedge).  No-ops    \
       when no realize was in flight. */                                      \
    thvm_realize_ceiling_cleanup();                                           \
    /* The wnf frames above the entry's position died with the fatal, but a   \
       nested wnf left its caller's position in WNF_S_POS. */                 \
    if (CURRENT_WNF_STATE != NULL) {                                          \
      WNF_S_POS = _thvm_s_pos_##tag;                                           \
    }                                                                          \
    WNF_HOLD_PRI = 0;                                                          \
    fprintf(stderr, "thvm_wl_" #tag ": thvm fatal caught - returning "        \
                    "LIBRARY_FUNCTION_ERROR (kernel preserved)\n");            \
    return LIBRARY_FUNCTION_ERROR;                                             \
  }
#define THVM_WL_DONE() (thvm_heap_exhaust_jmp = NULL)

EXTERN_C DLLEXPORT mint WolframLibrary_getVersion(void) {
  return WolframLibraryVersion;
}

// Manager for ConnectLibraryCallbackFunction["thvm_pri_cb", cf].  Stores
// the framework-assigned callback id so WL can pair it with a slot via
// thvm_wl_pri_last_cb_id[].
static mint LAST_PRI_CB_ID = 0;

static mbool pri_cb_manager(WolframLibraryData libData, mint id, MTensor data) {
  (void)libData; (void)data;
  LAST_PRI_CB_ID = id;
  return True;
}

// Defined with the ATP entries (thvmlink_atp.c): frees a kept completed
// system when its "AtpSystem" managed expression is collected.
static void atp_sys_manager(WolframLibraryData libData, mbool mode, mint id);

// The engine unloads the library once no LibraryFunction loaded from it is left
// (a package reload drops them all) and may map it again at another address, so
// each load registers its own managers and takes them away when it is unloaded.
// A name still registered at load would keep the engine calling the old address:
// the load fails instead.
EXTERN_C DLLEXPORT int WolframLibrary_initialize(WolframLibraryData libData) {
  CACHED_LIB_DATA = libData;
  if (libData->registerLibraryExpressionManager("ExternPin", extern_pin_manager) != 0) {
    return LIBRARY_FUNCTION_ERROR;
  }
  if (libData->registerLibraryExpressionManager("AtpSystem", atp_sys_manager) != 0) {
    libData->unregisterLibraryExpressionManager("ExternPin");
    return LIBRARY_FUNCTION_ERROR;
  }
  if (libData->registerLibraryCallbackManager("thvm_pri_cb", pri_cb_manager) != 0) {
    libData->unregisterLibraryExpressionManager("AtpSystem");
    libData->unregisterLibraryExpressionManager("ExternPin");
    return LIBRARY_FUNCTION_ERROR;
  }
  // Every Term the Wolfram Language holds is pinned through its wrapper, so a
  // realize may collect to keep the live cells in the low semi-space.
  thvm_gc_low_space(1);
  return LIBRARY_NO_ERROR;
}

// The managers go before the heap: releasing their handles reaches the pin table
// and the kept ATP systems.
EXTERN_C DLLEXPORT void WolframLibrary_uninitialize(WolframLibraryData libData) {
  libData->unregisterLibraryCallbackManager("thvm_pri_cb");
  libData->unregisterLibraryExpressionManager("AtpSystem");
  libData->unregisterLibraryExpressionManager("ExternPin");
  if (HEAP != NULL) {
    thvm_free();
  }
}

// === lifecycle ===
EXTERN_C DLLEXPORT int thvm_wl_init(WolframLibraryData libData, mint argc,
                                    MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  if (HEAP != NULL) {
    thvm_free();
  }
  thvm_init();
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_free(WolframLibraryData libData, mint argc,
                                    MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  if (HEAP != NULL) {
    thvm_free();
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_reset(WolframLibraryData libData, mint argc,
                                     MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  if (HEAP == NULL) {
    thvm_init();
  } else {
    // thvm_reset rewinds the dyn heap AND drops every cache that
    // shadows a dyn-heap loc (uop_const / uop_mov / lam_shape /
    // materialized_loc / pins / kernels).  The old in-line memset left
    // those caches intact, so the next rebuilt graph dereferenced a
    // stale const cell into the overwritten heap -> SIGSEGV (issue #2).
    thvm_reset();
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// === term packing ===
EXTERN_C DLLEXPORT int thvm_wl_term_new(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u8  sub = (u8) MArgument_getInteger(args[0]);
  u8  tag = (u8) MArgument_getInteger(args[1]);
  u32 ext = (u32)MArgument_getInteger(args[2]);
  u64 val = (u64)MArgument_getInteger(args[3]);
  // No automatic LAM_ERA_MASK injection here - this entry point is
  // also used by HeapInitialize's packCell to rebuild snapshot cells,
  // where val may refer to a book loc (not yet populated in the dyn
  // heap), and lam_seal_ext would walk the wrong cells.  WL's TLam
  // helper wires the mask via the dedicated thvm_wl_lam_seal_ext FFI
  // after the body is installed.
  Term t = term_new(sub, tag, ext, val);
  MArgument_setInteger(res, (mint)t);
  return LIBRARY_NO_ERROR;
}

// Compute the LAM ext for a freshly-constructed LAM whose body has
// been installed at HEAP[lam_loc].  Called from WL's TLam helper
// after THeapSet[loc, body], before packTerm seals the LAM.
//
// Today this calls `lam_seal_ext` which only sets LAM_ERA_MASK on
// 0-use binders; non-linear bodies get NO automatic DUP chain.
//
// IC-native auto-dup is implemented in src/lam/auto_dup.c
// (`lam_seal_ext_with_auto_dup`) and tested by tests/test_auto_dup.c
// for simple atomic non-linear use (x+x with NUM args, etc.).  The
// generic DUP-NOD commute rules for APP / OP2 / MAT live in
// src/interact/dup_{app,op2,mat}.c, so the runtime can structurally
// distribute DUPs through compound nodes.
//
// Wiring auto-dup as the WL default is gated on Levy-optimal sharing
// (or a selective skip for atomic non-linear binders): naive
// structural DUP commute through deep recursive bodies (Lazy.wl's
// splits TDef) blows up exponentially without optimality.  Until
// then, Lazy.wl uses linearity-friendly specialized helpers and
// callers that want auto-dup explicitly call
// `lam_seal_ext_with_auto_dup` from C.
EXTERN_C DLLEXPORT int thvm_wl_lam_seal_ext(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64 lam_loc  = (u64)MArgument_getInteger(args[0]);
  u32 base_ext = (u32)MArgument_getInteger(args[1]);
  u32 sealed   = lam_seal_ext_with_auto_dup(lam_loc, base_ext);
  MArgument_setInteger(res, (mint)sealed);
  return LIBRARY_NO_ERROR;
}

// Drops a Term's pin from the EXTERN_PINNED_TERMS table.  Mostly
// superseded by managed-expression auto-unpin (see
// thvm_wl_extern_pin_associate); kept for callers that want to
// release a pin explicitly without dropping the WL wrapper.
EXTERN_C DLLEXPORT int thvm_wl_term_unpin(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  extern_unpin_term(t);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Binds a fresh ManagedLibraryExpression["ExternPin"] handle id to
// the Term it should keep pinned.  When WL's GC eventually
// collects the handle, extern_pin_manager fires and the pin
// drops - standard Wolfram-host lifetime tracking.
EXTERN_C DLLEXPORT int thvm_wl_extern_pin_associate(WolframLibraryData libData,
                                                    mint argc, MArgument *args,
                                                    MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  Term t  = (Term)MArgument_getInteger(args[1]);
  if (id >= 0) extern_pin_handle_set((u64)id, t);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_extern_pin_count(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)EXTERN_PINNED_TERMS_LEN);
  return LIBRARY_NO_ERROR;
}

// Look up the current encoded Term for a pin handle id.  WL's
// TTerm wrapper caches the raw Term integer at construction time;
// after a copying GC moves the underlying heap loc, the cached raw
// is stale.  ttermRaw refreshes via this accessor before any C
// bridge call so downstream consumers always see the post-GC loc.
EXTERN_C DLLEXPORT int thvm_wl_extern_pin_handle_get(WolframLibraryData libData,
                                                     mint argc,
                                                     MArgument *args,
                                                     MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  if (id < 0) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  MArgument_setInteger(res, (mint)extern_pin_handle_get((u64)id));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_tag(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_tag(t));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_ext(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_ext(t));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_val(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_val(t));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_sub(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_sub_get(t));
  return LIBRARY_NO_ERROR;
}

// === heap ===
EXTERN_C DLLEXPORT int thvm_wl_heap_pos(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)HEAP_NEXT);
  return LIBRARY_NO_ERROR;
}

// Reclaim the dynamic heap an ATP run leaked into the shared context
// heap.  A completed TFindProof leaves every axiom/goal/engine/trace
// Term resident: the WL ProofObject builder decodes them by raw heap
// loc (decodeAtpTerm -> $heapReadFn) AFTER thvm_wl_atp_run_proof
// returns, so the run cannot pop its own terms.  Across repeated proofs
// in one kernel HEAP_NEXT then climbs monotonically (~2M cells/DeMorgan)
// until a heavy run trips the Cheney semi-space limit - a GC fires on a
// heap whose ATP terms are reachable only by raw loc (not in any root
// set), relocating cells out from under the loc integers a persistent
// KBO/LPO/FV index still holds -> SIGSEGV.  Fix: the WL ATP entry calls
// this AFTER decoding each outermost run (atpReleasingHeap), and BEFORE
// encoding the next, for a run that kept its cells: every requested
// return-spec is a loc-free WL expression by then.  The FIRST call is a
// no-op (nothing prior to reclaim), and so is a call with nothing
// allocated since the last one.  Reclaiming with a full Cheney collection
// (gc_collect) instead of a raw HEAP_NEXT pop is semi-space-consistent by
// construction: the prior run's ATP terms are unreachable once its
// ProofObject is decoded, so the collector frees them, while live tensors
// survive as roots (mixed-session safe).  The next run's thvm_atp_init
// re-invalidates the LPO/orient/unf/KBO memos + NULLs the rule/CP indexes,
// so nothing reads a stale loc.  Returns the new HEAP_NEXT.
//
// Why NOT a raw absolute-HEAP_NEXT pop (the historical design): the pop
// popped HEAP_NEXT back to a base captured under the ORIGINAL semi-space
// layout (from-space = lower half).  The in-loop ATP GC (thvm_atp_gc_collect)
// SWAPS the Cheney semi-spaces on every collection, so after an ODD number of
// a prior run's collects the active from-space is the UPPER half.  Popping
// HEAP_NEXT to a lower-half base then left HEAP_NEXT BELOW gc_from_start(),
// the heap-pressure check `HEAP_NEXT - gc_from_start()` underflowed (unsigned)
// to a huge value, forcing a spurious collection that evacuated nothing (the
// new run's terms sat outside from-space) and stranded them ABOVE HEAP_NEXT
// - subsequent allocations overwrote live rule/goal cells, corrupting the
// reduction order into a non-terminating search (a cross-run hang).  A
// collection sidesteps the absolute
// checkpoint entirely: it always leaves HEAP_NEXT correct relative to
// gc_from_start() regardless of swap parity.
static int      g_atp_heap_base_set = 0;
static uint64_t g_atp_heap_base     = 0;
EXTERN_C DLLEXPORT int thvm_wl_atp_heap_recycle(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc; (void)args;
  const char *branch;
  uint64_t base_before = g_atp_heap_base, hn = (uint64_t)HEAP_NEXT;
  if (!g_atp_heap_base_set) {
    // First outermost run: nothing prior to reclaim, so leave the heap
    // untouched (keeps a single-run trajectory byte-identical).  Record
    // the checkpoint for the debug line only.
    g_atp_heap_base     = hn;
    g_atp_heap_base_set = 1;
    branch = "init";
  } else if (hn == g_atp_heap_base) {
    // Nothing allocated since the last call: the run before gave its cells back.
    branch = "clean";
  } else if (gc_enabled()) {
    // Reclaim the previous run's leaked ATP terms with a full collection.
    // Semi-space-consistent by construction and mixed-session safe (live
    // tensors evacuate as roots; the prior run's now-unreachable ATP terms
    // are freed).  See the header comment for why the old absolute pop
    // diverged after an odd-parity swap.
    gc_collect(NULL, 0);
    // Cells moved: drop the (epoch, loc)-keyed KBO weight memo so no entry
    // survives to a relocated loc.  (thvm_atp_init also invalidates it; keep
    // this local so the invariant holds even if init's set changes.)
    thvm_kbo_invalidate();
    g_atp_heap_base = (uint64_t)HEAP_NEXT;
    // The previous run's proof-only trace in the permanent tail died with
    // its heap terms; reusing the tail keeps a session at one run's memory.
    heap_perm_reset();
    branch = "collect";
  } else {
    // GC disabled (single-region heap, no semi-space swaps): the absolute
    // pop is correct.  In range pops the prior run's terms; the reset bumps
    // the KBO memo epoch on a real pop.
    if (g_atp_heap_base <= hn) thvm_atp_heap_reset(g_atp_heap_base);
    else { thvm_kbo_invalidate(); g_atp_heap_base = hn; }
    heap_perm_reset();
    branch = "pop";
  }
  if (getenv("THVM_ATP_RECYCLE_DEBUG"))
    fprintf(stderr, "[atp-recycle] base=%llu HEAP_NEXT=%llu -> %llu branch=%s\n",
            (unsigned long long)base_before, (unsigned long long)hn,
            (unsigned long long)HEAP_NEXT, branch);
  MArgument_setInteger(res, (mint)HEAP_NEXT);
  return LIBRARY_NO_ERROR;
}

// Lower bound of the active heap region: live cells live in
// [gc_space_base(gc_from_start()), HEAP_NEXT), and WL iterators that walk
// the heap use this as the lower bound.  The lower semi-space starts at 1,
// since loc 0 reads as "none" and never holds a node.  Returns 0 when GC is
// disabled (single-region semantics).
EXTERN_C DLLEXPORT int thvm_wl_heap_base(WolframLibraryData libData,
                                         mint argc, MArgument *args,
                                         MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)gc_live_start());
  return LIBRARY_NO_ERROR;
}

// Manually trigger a Cheney collection.  Returns the new HEAP_NEXT
// (= live cell count after evacuation).  Roots beyond the side
// tables (extern pins, DEFS, KernelEntries, WNF_LAST_STACK) are
// collected internally; this entry point is for tests + diagnostics.
EXTERN_C DLLEXPORT int thvm_wl_gc_collect(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)libData; (void)argc; (void)args;
  gc_collect_low(NULL, 0);
  MArgument_setInteger(res, (mint)HEAP_NEXT);
  return LIBRARY_NO_ERROR;
}

// Frees each CPU buffer no live term reaches, as py_reclaim does for the Python
// host (tinygrad frees a Buffer on its last reference, device.py:133-134): a
// collection drops the dead heap cells, the marks preserve what the pin table
// (the TTerm wrappers the Wolfram Language holds), the definitions, the JIT
// captures and every surviving heap cell name, and the rest is freed.  Off
// Metal nothing else frees the buffer of a dropped wrapper.  A buffer a fired
// kernel read stays: the kernel's entry keeps its source graph until a reset.
// Returns the bytes freed; nothing is freed during a JIT capture, whose
// buffers are still being recorded.
EXTERN_C DLLEXPORT int thvm_wl_reclaim(WolframLibraryData libData,
                                       mint argc, MArgument *args,
                                       MArgument res) {
  (void)libData; (void)argc; (void)args;
  u64 before = cpu_buf_live_bytes();
  if (!jit_is_capturing() && CPU_BUFS != NULL) {
    gc_collect_low(NULL, 0);
    cpu_buf_clear_preserved(1);
    thvm_metal_buf_clear_preserved(1);
    if (mark_gc_preserve_host_roots(NULL, 0)) {
      mark_heap_rooted_preserve();
      jit_capture_mark_preserved();
      cpu_buf_pool_free_unpreserved(1);
    }
    cpu_buf_clear_preserved(1);
    thvm_metal_buf_clear_preserved(1);
  }
  u64 after = cpu_buf_live_bytes();
  MArgument_setInteger(res, (mint)(before > after ? before - after : 0));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_gc_count(WolframLibraryData libData,
                                        mint argc, MArgument *args,
                                        MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)gc_count());
  return LIBRARY_NO_ERROR;
}

// === JIT capture / replay (Phase 7 of the tinygrad-parity arc) ===

// jit_capture_begin / end / drop / replay / op_count primitives are
// in src/jit/capture.c.  Bridge surface returns 1-indexed slot ids
// to WL; slot 0 means "no slot available" and is returned on error.

EXTERN_C DLLEXPORT int thvm_wl_jit_capture_begin(WolframLibraryData libData,
                                                 mint argc, MArgument *args,
                                                 MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)jit_capture_begin());
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_capture_end_result(WolframLibraryData libData,
                                                      mint argc, MArgument *args,
                                                      MArgument res) {
  (void)libData; (void)argc;
  Term root = (Term)MArgument_getInteger(args[0]);
  jit_capture_end_with_result(root);
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// Multi-root capture-end: args[0] is a rank-1 Integer MTensor of the
// captured function's result handle Terms.  Used when the JIT'd function
// returns a LIST of tensors (e.g. TGrad over several params) so every
// returned buffer is marked needed -> pinned + replayed (issue #5).
EXTERN_C DLLEXPORT int thvm_wl_jit_capture_end_result_multi(WolframLibraryData libData,
                                                            mint argc, MArgument *args,
                                                            MArgument res) {
  (void)libData; (void)argc;
  MTensor t   = MArgument_getMTensor(args[0]);
  mint    n   = libData->MTensor_getFlattenedLength(t);
  mint   *src = libData->MTensor_getIntegerData(t);
  Term roots[256];
  u32  n_roots = (n > 256) ? 256 : (u32)n;
  for (u32 i = 0; i < n_roots; i++) roots[i] = (Term)src[i];
  jit_capture_end_with_results(roots, n_roots);
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_capture_drop(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  jit_capture_drop(slot);
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_capture_op_count(WolframLibraryData libData,
                                                    mint argc, MArgument *args,
                                                    MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)jit_capture_op_count(slot));
  return LIBRARY_NO_ERROR;
}

// A capture that will be pruned keeps the buffers of the host's tensors out of
// its replay packing (jit_capture_hold_host).  Called between begin and end.
EXTERN_C DLLEXPORT int thvm_wl_jit_capture_hold_host(WolframLibraryData libData,
                                                     mint argc, MArgument *args,
                                                     MArgument res) {
  (void)libData; (void)argc;
  jit_capture_hold_host((u32)MArgument_getInteger(args[0]));
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// tinygrad's TinyJit(prune=True) (engine/jit.py:14-22): the ops of the capture
// that read no declared input, directly or through another op, have run for the
// last time.  Called after thvm_wl_jit_capture_set_inputs.  Returns the ops
// pruned.
EXTERN_C DLLEXPORT int thvm_wl_jit_capture_prune(WolframLibraryData libData,
                                                 mint argc, MArgument *args,
                                                 MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)jit_capture_prune(slot));
  return LIBRARY_NO_ERROR;
}

// One arena for the capture's temporaries (jit_plan); the tensors the host
// holds are pinned terms.  Called last, after the prune.  Returns the buffers
// moved.
EXTERN_C DLLEXPORT int thvm_wl_jit_plan(WolframLibraryData libData,
                                        mint argc, MArgument *args,
                                        MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)jit_plan(slot, NULL, 0));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_capture_ops(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  u32 n    = jit_capture_op_count(slot);
  u32 row_width = JIT_CAPTURE_EXPORT_ROW_WIDTH;
  mint dims[1] = { (mint)(2 + n * row_width) };
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  u64 *tmp = (u64 *)calloc((size_t)dims[0], sizeof(u64));
  if (tmp == NULL) {
    dst[0] = 0;
    dst[1] = row_width;
    MArgument_setMTensor(res, out);
    return LIBRARY_NO_ERROR;
  }
  u32 written = jit_capture_export_ops(slot, tmp, (u32)dims[0]);
  for (u32 i = 0; i < (u32)dims[0]; i++) {
    dst[i] = i < written ? (mint)tmp[i] : 0;
  }
  free(tmp);
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_replay(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)jit_replay(slot));
  return LIBRARY_NO_ERROR;
}

// Convert a rank-1 Integer MTensor of TenDesc tids into their buf_ids.
// `out` must hold at least `*n` u32; returns the buf_id array (== out).
static u32 *jit_tids_to_buf_ids(WolframLibraryData libData, MTensor t,
                                u32 *out_stack, u32 cap, u32 *n_out) {
  mint  n   = libData->MTensor_getFlattenedLength(t);
  mint *src = libData->MTensor_getIntegerData(t);
  u32  *ids = ((u32)n <= cap) ? out_stack
                              : (u32 *)malloc((size_t)n * sizeof(u32));
  if (ids == NULL) { *n_out = 0; return NULL; }
  for (mint i = 0; i < n; i++) {
    u32 tid = (u32)src[i];
    ids[i]  = (tid != 0 && tid < TENS_NEXT) ? TENS[tid].buf_id : 0;
  }
  *n_out = (u32)n;
  return ids;
}

// Declare this JIT slot's input tensors (by tid); their buf_ids become the
// input_replace baseline (jit_capture_set_inputs).  Called after capture.
EXTERN_C DLLEXPORT int thvm_wl_jit_capture_set_inputs(WolframLibraryData libData,
                                                      mint argc, MArgument *args,
                                                      MArgument res) {
  (void)argc;
  u32     slot = (u32)MArgument_getInteger(args[0]);
  MTensor t    = MArgument_getMTensor(args[1]);
  u32     stack[16], n = 0;
  u32    *ids = jit_tids_to_buf_ids(libData, t, stack, 16, &n);
  if (ids != NULL) {
    jit_capture_set_inputs(slot, ids, n);
    if (ids != stack) free(ids);
  }
  MArgument_setInteger(res, (mint)n);
  return LIBRARY_NO_ERROR;
}

// {tid, inputs...}: whether the tensor's value differs between the calls of
// the function recorded now: it reads an input's buffer or one a recorded op
// writes.
EXTERN_C DLLEXPORT int thvm_wl_jit_capture_varies(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  (void)argc;
  MTensor t   = MArgument_getMTensor(args[0]);
  mint  n     = libData->MTensor_getFlattenedLength(t);
  mint *tids  = libData->MTensor_getIntegerData(t);
  u32   tid   = n > 0 ? (u32)tids[0] : 0;
  int   found = jit_capture_writes_tensor(tid);
  for (mint i = 1; i < n && !found && tid != 0 && tid < TENS_NEXT; i++) {
    u32 in = (u32)tids[i];
    found = in != 0 && in < TENS_NEXT && TENS[in].buf_id == TENS[tid].buf_id
         && TENS[in].backend == TENS[tid].backend;
  }
  MArgument_setInteger(res, (mint)found);
  return LIBRARY_NO_ERROR;
}

// Replay substituting this call's fresh input tensors (by tid) at the
// captured input sites (tinygrad input_replace; jit_replay_with_inputs).
EXTERN_C DLLEXPORT int thvm_wl_jit_replay_with_inputs(WolframLibraryData libData,
                                                      mint argc, MArgument *args,
                                                      MArgument res) {
  (void)argc;
  u32     slot = (u32)MArgument_getInteger(args[0]);
  MTensor t    = MArgument_getMTensor(args[1]);
  u32     stack[16], n = 0;
  u32    *ids = jit_tids_to_buf_ids(libData, t, stack, 16, &n);
  u32     r   = 0;
  if (ids != NULL) {
    r = jit_replay_with_inputs(slot, ids, n);
    if (ids != stack) free(ids);
  }
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// The capture args[0] as the file args[3] (jit_save).  args[1] is the number of
// results, the results' terms and the refs' terms; args[2] further metadata as
// `,"key":"value"..`.  "", or why it cannot be saved.
EXTERN_C DLLEXPORT int thvm_wl_jit_save(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)argc;
  MTensor     t    = MArgument_getMTensor(args[1]);
  Term const *all  = (Term const *)libData->MTensor_getIntegerData(t);
  u32         n    = (u32)libData->MTensor_getFlattenedLength(t);
  u32         rets = (u32)all[0];
  char       *more = MArgument_getUTF8String(args[2]);
  char       *path = MArgument_getUTF8String(args[3]);
  char const *why  = jit_save((u32)MArgument_getInteger(args[0]), all + 1, rets, all + 1 + rets, n - 1 - rets,
                              more, path);
  libData->UTF8String_disown(more);
  libData->UTF8String_disown(path);
  MArgument_setUTF8String(res, (char *)(why != NULL ? why : ""));
  return LIBRARY_NO_ERROR;
}

static char const *JIT_LOAD_WHY = "";

// The file args[0] in a new slot (jit_load).  args[1] is the number of results and
// the refs' terms.  {slot, the results' terms..}; slot 0: thvm_wl_jit_load_error
// says why.
EXTERN_C DLLEXPORT int thvm_wl_jit_load(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)argc;
  char       *path = MArgument_getUTF8String(args[0]);
  MTensor     t    = MArgument_getMTensor(args[1]);
  Term const *all  = (Term const *)libData->MTensor_getIntegerData(t);
  u32         refs = (u32)libData->MTensor_getFlattenedLength(t) - 1;
  mint        n    = (mint)all[0] + 1;
  MTensor     out;
  libData->MTensor_new(MType_Integer, 1, &n, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  memset(dst, 0, (size_t)n * sizeof *dst);
  u32         slot = 0;
  char const *why  = jit_load(path, all + 1, refs, &slot, (Term *)dst + 1, (u32)n - 1);
  dst[0]       = (mint)slot;
  JIT_LOAD_WHY = why != NULL ? why : "";
  libData->UTF8String_disown(path);
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_jit_load_error(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setUTF8String(res, (char *)JIT_LOAD_WHY);
  return LIBRARY_NO_ERROR;
}

// The words of tensor args[0]'s views (tensor_view_words).
EXTERN_C DLLEXPORT int thvm_wl_tensor_view_words(WolframLibraryData libData, mint argc,
                                                 MArgument *args, MArgument res) {
  (void)argc;
  i64  words[512];
  mint n = (mint)tensor_view_words((u32)MArgument_getInteger(args[0]), words, 512);
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, &n, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint i = 0; i < n; i++) dst[i] = (mint)words[i];
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_heap_alloc(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64 size = (u64)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)heap_alloc(size));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_heap_read(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64 loc = (u64)MArgument_getInteger(args[0]);
  if (loc >= thvm_heap_map_cells()) {
    return LIBRARY_DIMENSION_ERROR;
  }
  MArgument_setInteger(res, (mint)heap_read(loc));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_heap_set(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64  loc = (u64) MArgument_getInteger(args[0]);
  Term t   = (Term)MArgument_getInteger(args[1]);
  if (loc >= thvm_heap_map_cells()) {
    return LIBRARY_DIMENSION_ERROR;
  }
  heap_set(loc, t);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// === reduce / stats ===
// THVM_ATP_RECYCLE_DEBUG probe: the kernel's LibraryLink abort flag,
// sampled at the boundaries of the long tensor calls (TNetTrain drives
// ONE thvm_wl_wnf for the whole training loop).  A 0 -> 1 flip across
// the call windows exactly where the post-train ATP wedge arms.
static int wl_wnf_dbg(void) {
  static int v = -1;
  if (v < 0) v = getenv("THVM_ATP_RECYCLE_DEBUG") ? 1 : 0;
  return v;
}
EXTERN_C DLLEXPORT int thvm_wl_wnf(WolframLibraryData libData, mint argc,
                                   MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  int dbg = wl_wnf_dbg();
  THVM_WL_RECOVER(wnf);
  if (dbg) {
    fprintf(stderr, "[wnf-dbg] enter abortq=%d rss=%lldMB\n",
            (int)libData->AbortQ(), (long long)(thvm_atp_live_rss_bytes() >> 20));
    fflush(stderr);
  }
  Term r = wnf(t);
  THVM_WL_DONE();
  if (dbg) {
    fprintf(stderr, "[wnf-dbg] exit abortq=%d rss=%lldMB\n",
            (int)libData->AbortQ(), (long long)(thvm_atp_live_rss_bytes() >> 20));
    fflush(stderr);
  }
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Full normal-form reduction: sweeps the heap and fires every
// redex via redex_fire (see src/wnf/nf.c).  Used by callers that
// want every chain-rule-produced UOp surfaced before materialize
// (otherwise wnf's WHNF discipline leaves grads nested inside
// elementwise wrappers unfired).  Excludes TAG_REF / TAG_ALO from
// eager firing - recursive named definitions would non-
// terminatingly unfold.
EXTERN_C DLLEXPORT int thvm_wl_nf(WolframLibraryData libData, mint argc,
                                  MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  // nf fires the redexes, then cnf_inert resolves the DP wrappers wnf leaves
  // (Levy-opaque) without firing a PRI: TNf builds a step, the wnf that runs
  // it fires the step's callbacks.
  THVM_WL_RECOVER(nf);
  Term r = nf(t);
  r = cnf_inert(r);
  THVM_WL_DONE();
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// thvm_wl_cnf - collapsed-normal-form readback exposed to WL as TCnf.
// Lifts SUPs to the top recursively; fires plain DUP-XXX during the
// walk.  Useful when callers want a DP-free reading of a term without
// the heap-wide nf sweep.
EXTERN_C DLLEXPORT int thvm_wl_cnf(WolframLibraryData libData, mint argc,
                                   MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  THVM_WL_RECOVER(cnf);
  Term r = cnf(t);
  THVM_WL_DONE();
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// thvm_wl_collapse - enumerate SUP-tree leaves of a term.
// Walks `t` recursively: at each step cnfs to surface a head;
// SUP -> recurse into both branches; ERA -> drop; otherwise -> emit.
// Returns the leaves as a 1-D Integer MTensor (each entry a packed
// Term).  Cap defaults to 65536; callers can pass a smaller cap if
// they only need the first N hits.  See src/collapse/_.c.
EXTERN_C DLLEXPORT int thvm_wl_collapse(WolframLibraryData libData,
                                        mint argc, MArgument *args,
                                        MArgument res) {
  (void)argc;
  Term t   = (Term)MArgument_getInteger(args[0]);
  u64  cap = (u64) MArgument_getInteger(args[1]);
  if (cap == 0 || cap > (1u << 20)) cap = (1u << 16);
  // Kept across calls, so a fatal caught mid-collapse leaks nothing.
  static Term *buf     = NULL;
  static u64   buf_cap = 0;
  if (cap > buf_cap) {
    Term *grown = (Term *)realloc(buf, cap * sizeof(Term));
    if (grown == NULL) {
      return LIBRARY_FUNCTION_ERROR;
    }
    buf     = grown;
    buf_cap = cap;
  }
  THVM_WL_RECOVER(collapse);
  u64 n = thvm_collapse(t, buf, cap);
  THVM_WL_DONE();
  MTensor out;
  mint dims[1] = { (mint)n };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &out);
  if (err != LIBRARY_NO_ERROR) {
    return err;
  }
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u64 i = 0; i < n; i++) dst[i] = (mint)buf[i];
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Step-bounded reduce.  max_steps == 0 == unbounded (same as wnf).
EXTERN_C DLLEXPORT int thvm_wl_wnf_n(WolframLibraryData libData, mint argc,
                                     MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t          = (Term)MArgument_getInteger(args[0]);
  u64  max_steps  = (u64) MArgument_getInteger(args[1]);
  THVM_WL_RECOVER(wnf_n);
  Term r = wnf_n(t, max_steps);
  THVM_WL_DONE();
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_stack_size(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)WNF_LAST_STACK_LEN);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_stack_get(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 i = (u32)MArgument_getInteger(args[0]);
  Term t = (i < WNF_LAST_STACK_LEN) ? WNF_LAST_STACK[i] : 0;
  MArgument_setInteger(res, (mint)t);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_itrs(WolframLibraryData libData, mint argc,
                                    MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)ITRS);
  return LIBRARY_NO_ERROR;
}

// === hot-path counters ===
// Snapshot the per-context HotCounters block into a {Integer, 1}
// MTensor.  Order matches `hot_counters_snapshot` in
// `src/instrument/hot_counters.c` and `$hotCounterNames` in
// `wl/THVMLink/Kernel/Profile.wl` - keep them in sync.
EXTERN_C DLLEXPORT int thvm_wl_hot_counters(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)argc; (void)args;
  u64 buf[HOT_COUNTER_COUNT];
  hot_counters_snapshot(buf);
  mint dims[1] = {(mint)HOT_COUNTER_COUNT};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < HOT_COUNTER_COUNT; i++) dst[i] = (mint)buf[i];
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_hot_counters_reset(WolframLibraryData libData, mint argc,
                                                  MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  hot_counters_reset();
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// === multicomputation reduction trace ===
// WL surface for the MultiEvent log (src/instrument/multi.c, gated by
// THVM_TRACE - which the WL dylib *is* built with; see the Makefile).
// thvm_wl_multi_trace_supported returns 1 in a trace build, 0 in the
// stub build below so the WL side (Multicomputation.wl) can degrade
// gracefully.  Event rows carry {id, rule, family, term_a, term_b,
// delta_label, consumed[0], consumed[1]}; thvm_wl_multi_trace_snapshot
// returns the whole log as a {Integer, 2} MTensor (n x 8).  Names
// come from thvm_wl_multi_rule_name / thvm_wl_multi_family_name (the
// C side owns the RULE_* / MULTI_* -> string tables).
// MULTI_WIRE_NONE (M1 sentinel for "no producer recorded") shows up
// as 0xFFFFFFFF in the consumed columns and is translated to -1 by
// the WL wrapper.
#ifdef THVM_TRACE

EXTERN_C DLLEXPORT int thvm_wl_multi_trace_supported(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_multi_trace_init(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  multi_trace_init((u64)MArgument_getInteger(args[0]));   // 0 -> default cap
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_multi_trace_free(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  multi_trace_free();
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// Set the per-context runtime flag (0 = off, 1 = recording).
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_set(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  CURRENT_CTX->trace = (u8)(MArgument_getInteger(args[0]) != 0);
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_multi_trace_count(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)multi_trace_count());
  return LIBRARY_NO_ERROR;
}

// {Integer, 2} MTensor, one row per event: {id, rule, family,
// term_a, term_b, delta_label, consumed[0], consumed[1]}.
// MULTI_WIRE_NONE is widened to a signed i64 -1 so WL sees `-1` rather
// than the raw 4294967295 (= u32 sentinel).
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_snapshot(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)argc; (void)args;
  u64  n = multi_trace_count();
  MTensor out;
  mint dims[2] = { (mint)n, 8 };
  int err = libData->MTensor_new(MType_Integer, 2, dims, &out);
  if (err != LIBRARY_NO_ERROR) return err;
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u64 i = 0; i < n; i++) {
    const MultiEvent *e = multi_trace_get(i);
    dst[8*i + 0] = (mint)e->id;
    dst[8*i + 1] = (mint)e->rule;
    dst[8*i + 2] = (mint)e->family;
    dst[8*i + 3] = (mint)e->term_a;
    dst[8*i + 4] = (mint)e->term_b;
    dst[8*i + 5] = (mint)e->delta_label;
    dst[8*i + 6] = (e->consumed[0] == MULTI_WIRE_NONE)
                   ? (mint)-1 : (mint)e->consumed[0];
    dst[8*i + 7] = (e->consumed[1] == MULTI_WIRE_NONE)
                   ? (mint)-1 : (mint)e->consumed[1];
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_multi_rule_name(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  MArgument_setUTF8String(res, (char *)multi_rule_name((u8)MArgument_getInteger(args[0])));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_multi_family_name(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  MArgument_setUTF8String(res, (char *)multi_family_name((u8)MArgument_getInteger(args[0])));
  return LIBRARY_NO_ERROR;
}

/* Snapshot multi_wire_prov[0 .. HEAP_NEXT) so the host can derive a
   per-event "produced" set: locs whose wire_prov[loc] == E.id are
   the cells E wrote during its rewrite.  Sentinel MULTI_WIRE_NONE
   (no producer recorded) is translated to -1 for WL ergonomics.
   Must be called BEFORE multi_trace_free wipes the table. */
EXTERN_C DLLEXPORT int thvm_wl_multi_wire_prov_snapshot(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)argc; (void)args;
  u64 n = CURRENT_CTX->heap_next;
  MTensor out;
  mint dims[1] = { (mint)n };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &out);
  if (err != LIBRARY_NO_ERROR) return err;
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u64 i = 0; i < n; i++) {
    u32 v = multi_wire_prov_get(i);
    dst[i] = (v == MULTI_WIRE_NONE) ? (mint)-1 : (mint)v;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

#else  // !THVM_TRACE - stubs so the dylib still links and the WL
       // surface reports "trace not compiled in" instead of failing
       // to load.

EXTERN_C DLLEXPORT int thvm_wl_multi_trace_supported(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_init(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_free(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_set(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_count(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_trace_snapshot(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)argc; (void)args;
  MTensor out;
  mint dims[2] = { 0, 8 };  // matches the trace-build snapshot shape
  int err = libData->MTensor_new(MType_Integer, 2, dims, &out);
  if (err != LIBRARY_NO_ERROR) return err;
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_rule_name(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setUTF8String(res, (char *)"RULE?");
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_family_name(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setUTF8String(res, (char *)"FAMILY?");
  return LIBRARY_NO_ERROR;
}
EXTERN_C DLLEXPORT int thvm_wl_multi_wire_prov_snapshot(WolframLibraryData libData,
        mint argc, MArgument *args, MArgument res) {
  (void)argc; (void)args;
  MTensor out;
  mint dims[1] = { 0 };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &out);
  if (err != LIBRARY_NO_ERROR) return err;
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

#endif // THVM_TRACE

// === redex enumeration / single-redex firing ===
// Pattern matches TStack: snapshot into a static buffer, then expose
// length + indexed get.  thvm_wl_redex_snapshot takes a single root
// (0 = "no root, heap scan only") and returns the redex count.
//
// thvm_wl_interact takes a redex Term and returns the rewrite result
// (0 if the input wasn't actually a redex - WL converts to Failure).

#define REDEX_BUF_CAP 4096
static Term REDEX_BUF[REDEX_BUF_CAP];
static u32  REDEX_BUF_N = 0;

EXTERN_C DLLEXPORT int thvm_wl_redex_snapshot(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  // args[0] is a rank-1 Integer MTensor of root Terms (may be empty
  // for pure heap-scan).
  MTensor t = MArgument_getMTensor(args[0]);
  mint n    = libData->MTensor_getFlattenedLength(t);
  mint *src = libData->MTensor_getIntegerData(t);
  Term roots[64];
  u32  n_roots = (n > 64) ? 64 : (u32)n;
  for (u32 i = 0; i < n_roots; i++) roots[i] = (Term)src[i];
  REDEX_BUF_N = redex_enumerate(roots, n_roots, REDEX_BUF, REDEX_BUF_CAP);
  MArgument_setInteger(res, (mint)REDEX_BUF_N);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_redex_get(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 i = (u32)MArgument_getInteger(args[0]);
  Term t = (i < REDEX_BUF_N) ? REDEX_BUF[i] : 0;
  MArgument_setInteger(res, (mint)t);
  return LIBRARY_NO_ERROR;
}

// === step session ===
// Persistent across calls.  TStepBegin / TStep / TStepFresh /
// TStepEnd let the WL stepper amortise the heap scan over many
// fires.  thvm_wl_step_begin runs one full enumerate to seed the
// initial redex set; thvm_wl_step_fire does parent-slot patching
// via the inverse index in O(uses-of-redex); thvm_wl_step_fresh
// returns redex-status flips since the previous call.

EXTERN_C DLLEXPORT int thvm_wl_step_begin(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  MTensor t = MArgument_getMTensor(args[0]);
  mint n    = libData->MTensor_getFlattenedLength(t);
  mint *src = libData->MTensor_getIntegerData(t);
  Term roots[64];
  u32  n_roots = (n > 64) ? 64 : (u32)n;
  for (u32 i = 0; i < n_roots; i++) roots[i] = (Term)src[i];
  u32 seed = redex_step_attach(roots, n_roots);
  MArgument_setInteger(res, (mint)seed);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_step_fire(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term redex = (Term)MArgument_getInteger(args[0]);
  Term r = redex_step_fire(redex);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_step_fresh(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  REDEX_BUF_N = redex_step_drain_fresh(REDEX_BUF, REDEX_BUF_CAP);
  MArgument_setInteger(res, (mint)REDEX_BUF_N);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_step_end(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  redex_step_detach();
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// === tensors ===
// TTensor constructors, inspection, refcount hooks.  Shapes and data
// arrive as Integer / Real arrays; we pack into Shape / dtype bits
// on the C side and return a TAG_TEN-tagged term (packed Term value).

// raw[0..n) as u32s into out; 0 when one is negative or past UINT32_MAX (a
// kvar-packed dim, KVAR_BASE | id, is a u32).
static int wl_u32s(mint const *raw, mint n, u32 *out) {
  for (mint i = 0; i < n; i++) {
    if (raw[i] < 0 || raw[i] > (mint)UINT32_MAX) {
      return 0;
    }
    out[i] = (u32)raw[i];
  }
  return 1;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_alloc(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  // args[0] = dtype code; args[1] = shape MTensor (rank-1 integers).
  mint dtype   = MArgument_getInteger(args[0]);
  MTensor sh   = MArgument_getMTensor(args[1]);
  mint *dims   = libData->MTensor_getIntegerData(sh);
  mint rank    = libData->MTensor_getFlattenedLength(sh);
  Shape shape = {0};
  shape.ndim = (u32)rank;
  if (rank > MAX_DIM || !wl_u32s(dims, rank, shape.dims) || shape_numel_wide(shape.ndim, shape.dims) >= KVAR_BASE) {
    return LIBRARY_DIMENSION_ERROR;
  }
  u32 id = tensor_alloc(CURRENT_BACKEND, shape, (u32)dtype);
  // Return the full TAG_TEN term (packed), so WL-side TTerm wrappers
  // can inspect tag/ext/val uniformly with other terms.
  Term t = term_new(0, TAG_TEN, (u32)dtype, id);
  MArgument_setInteger(res, (mint)t);
  return LIBRARY_NO_ERROR;
}

// === Symbolic-shape (kvar) surface =================================
// Allocate a symbolic dim Variable in [lo, hi]; returns its id.
EXTERN_C DLLEXPORT int thvm_wl_kvar_alloc(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 lo = (u32)MArgument_getInteger(args[0]);
  u32 hi = (u32)MArgument_getInteger(args[1]);
  MArgument_setInteger(res, (mint)kvar_alloc(NULL, lo, hi));
  return LIBRARY_NO_ERROR;
}

// Return a kvar's upper bound (the static buffer extent its axes carry).
EXTERN_C DLLEXPORT int thvm_wl_kvar_hi(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  MArgument_setInteger(res, (mint)kvar_hi((u32)MArgument_getInteger(args[0])));
  return LIBRARY_NO_ERROR;
}

// Bind a kvar's runtime value (the loop bound) for the next realize.
EXTERN_C DLLEXPORT int thvm_wl_kvar_set_runtime(WolframLibraryData libData, mint argc,
                                                MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  kvar_set_runtime((u32)MArgument_getInteger(args[0]),
                   (u32)MArgument_getInteger(args[1]));
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Reinterpret a TEN's axis as a symbolic (kvar) dim.  The buffer stays sized
// at the axis's current literal extent (which MUST equal kvar_hi(vid)); the
// shape dim becomes kvar-packed so the lift emits a kvar RANGE there and the
// loop runs the bound value.  Returns the (in-place mutated) term, 0 on a
// hi-mismatch / bad axis.
EXTERN_C DLLEXPORT int thvm_wl_mark_symbolic_axis(WolframLibraryData libData, mint argc,
                                                  MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term ten  = (Term)MArgument_getInteger(args[0]);
  u32  axis = (u32)MArgument_getInteger(args[1]);
  u32  vid  = (u32)MArgument_getInteger(args[2]);
  u32  tid  = (u32)term_val(ten);
  if (tid != 0 && tid < TENS_NEXT && axis < TENS[tid].view.shape.ndim
      && kvar_hi(vid) == TENS[tid].view.shape.dims[axis]) {
    // Non-mutating: build a VIEW ALIAS (shares the buffer) with the marked
    // axis, leaving the original tensor UNCHANGED - so a persistent KV-cache
    // can be re-marked every decode step without its extent drifting (a
    // mutated cache re-marked at step 2 had extent != hi -> wrong view).
    View v = TENS[tid].view;
    v.shape.dims[axis] = kvar_pack_extent(vid);
    u32 nv = tensor_view_of(tid, v);
    MArgument_setInteger(res, (mint)term_new(0, TAG_TEN, TENS[nv].dtype, nv));
  } else {
    MArgument_setInteger(res, 0);
  }
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_write(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint id      = MArgument_getInteger(args[0]);
  MTensor data = MArgument_getMTensor(args[1]);
  mint n       = libData->MTensor_getFlattenedLength(data);
  TenDesc *d   = &TENS[id];
  // WL passes Real -> double / Integer -> mint; both go through a
  // per-dtype convert+pack into the tensor's native storage.
  if (dtype_is_float(d->dtype)) {
    double *src = libData->MTensor_getRealData(data);
    if (d->dtype == DT_FP32) {
      f32 *tmp = (f32 *)malloc((size_t)n * sizeof(f32));
      for (mint i = 0; i < n; i++) tmp[i] = (f32)src[i];
      d->backend->buf_write(d->buf_id, tmp, (u64)n * sizeof(f32));
      free(tmp);
    } else if (d->dtype == DT_FP64) {
      // Already double-precision - pass through.
      d->backend->buf_write(d->buf_id, src, (u64)n * sizeof(f64));
    } else if (d->dtype == DT_FP16 || d->dtype == DT_BF16) {
      // Promote double -> f32 -> narrow float; lane.c handles the
      // round-to-nearest-even bit pack.
      f32 *tmp32 = (f32 *)malloc((size_t)n * sizeof(f32));
      for (mint i = 0; i < n; i++) tmp32[i] = (f32)src[i];
      u16 *tmp16 = (u16 *)malloc((size_t)n * sizeof(u16));
      from_fp32_lane(tmp16, d->dtype, tmp32, (u32)n);
      d->backend->buf_write(d->buf_id, tmp16, (u64)n * sizeof(u16));
      free(tmp32);
      free(tmp16);
    } else if (d->dtype == DT_FP8E4M3 || d->dtype == DT_FP8E5M2) {
      f32 *tmp32 = (f32 *)malloc((size_t)n * sizeof(f32));
      for (mint i = 0; i < n; i++) tmp32[i] = (f32)src[i];
      u8 *tmp8 = (u8 *)malloc((size_t)n * sizeof(u8));
      from_fp32_lane(tmp8, d->dtype, tmp32, (u32)n);
      d->backend->buf_write(d->buf_id, tmp8, (u64)n * sizeof(u8));
      free(tmp32);
      free(tmp8);
    } else {
      fprintf(stderr, "tensor_write: float dtype %u not yet wired\n", d->dtype);
      return LIBRARY_FUNCTION_ERROR;
    }
  } else if (dtype_is_int(d->dtype) || dtype_is_bool(d->dtype)) {
    mint *src = libData->MTensor_getIntegerData(data);
    u64 nbytes = dtype_storage_bytes(d->dtype, (u64)n);
    void *tmp = malloc((size_t)nbytes);
    switch (d->dtype) {
      case DT_BOOL:   { u8  *t8  = (u8  *)tmp; for (mint i = 0; i < n; i++) t8 [i] = (u8 )(src[i] & 1); break; }
      case DT_INT8:   { i8  *t8  = (i8  *)tmp; for (mint i = 0; i < n; i++) t8 [i] = (i8 )src[i]; break; }
      case DT_UINT8:  { u8  *t8  = (u8  *)tmp; for (mint i = 0; i < n; i++) t8 [i] = (u8 )src[i]; break; }
      case DT_INT16:  { i16 *t16 = (i16 *)tmp; for (mint i = 0; i < n; i++) t16[i] = (i16)src[i]; break; }
      case DT_UINT16: { u16 *t16 = (u16 *)tmp; for (mint i = 0; i < n; i++) t16[i] = (u16)src[i]; break; }
      case DT_INT32:  { i32 *t32 = (i32 *)tmp; for (mint i = 0; i < n; i++) t32[i] = (i32)src[i]; break; }
      case DT_UINT32: { u32 *t32 = (u32 *)tmp; for (mint i = 0; i < n; i++) t32[i] = (u32)src[i]; break; }
      case DT_INT64:  { i64 *t64 = (i64 *)tmp; for (mint i = 0; i < n; i++) t64[i] = (i64)src[i]; break; }
      case DT_UINT64: { u64 *t64 = (u64 *)tmp; for (mint i = 0; i < n; i++) t64[i] = (u64)src[i]; break; }
      default:
        free(tmp);
        fprintf(stderr, "tensor_write: int dtype %u unsupported\n", d->dtype);
        return LIBRARY_FUNCTION_ERROR;
    }
    d->backend->buf_write(d->buf_id, tmp, nbytes);
    free(tmp);
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// tensor_read returns a NumericArray of the tensor's dtype + full
// multi-dimensional shape.  NumericArray maps directly onto the
// C-side buffer layout (no f32 -> f64 conversion), so a Real32
// tensor round-trips back to a Real32 NumericArray with no loss
// or copy beyond the single memcpy into NumericArray-owned storage.
// A NumericArray read above this many elements is treated as a runaway (e.g. an
// unbound/unresolved symbolic dim) and refused - the WolframKernel stays alive
// rather than OOM'ing, in the spirit of the heap-exhaust longjmp guard.
#define THVM_WL_READ_NUMEL_CAP (1ULL << 31)

// Resolve a tensor's view dims to their per-realize BOUND (kvar_extent_runtime),
// stripping any kvar-packed extent so a symbolic dim can never reach
// MNumericArray_new (or WL-side shape arithmetic) at its raw 2^31-ish id.
// Writes the resolved dims into out_dims and returns the element count.
static u64 wl_resolved_dims(TenDesc const *d, mint *out_dims) {
  u64 numel = 1;
  for (u32 i = 0; i < d->view.shape.ndim; i++) {
    u32 e = kvar_extent_runtime(d->view.shape.dims[i]);
    out_dims[i] = (mint)e;
    numel *= (u64)e;
  }
  return numel;
}

// LibraryLink refuses to return reals with an infinity or a NaN among them
// (LibraryFunction::fpexc).  Such an array goes back as its bits, unsigned
// integers of the same width and shape, which realArray (Tensor.wl) reads.
static MNumericArray wl_reals_or_bits(WolframLibraryData libData, MNumericArray na) {
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  numericarray_data_t t = naf->MNumericArray_getType(na);
  if (t != MNumericArray_Type_Real32 && t != MNumericArray_Type_Real64) {
    return na;
  }
  int  single  = t == MNumericArray_Type_Real32;
  mint n       = naf->MNumericArray_getFlattenedLength(na);
  void *src    = naf->MNumericArray_getData(na);
  u32  special = 0;
  for (mint i = 0; i < n; i++) {
    special |= single ? (((u32 *)src)[i] & 0x7F800000u) == 0x7F800000u
                      : (((u64 *)src)[i] & 0x7FF0000000000000ull) == 0x7FF0000000000000ull;
  }
  if (!special) {
    return na;
  }
  MNumericArray bits;
  naf->MNumericArray_new(single ? MNumericArray_Type_UBit32 : MNumericArray_Type_UBit64,
                         naf->MNumericArray_getRank(na), naf->MNumericArray_getDimensions(na), &bits);
  memcpy(naf->MNumericArray_getData(bits), src, (size_t)n * (single ? 4 : 8));
  naf->MNumericArray_free(na);
  return bits;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_dtype(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  MArgument_setInteger(res, (mint)TENS[MArgument_getInteger(args[0])].dtype);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_read(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  mint     id = MArgument_getInteger(args[0]);
  TenDesc *d  = &TENS[id];

  mint dims[MAX_DIM];
  mint rank = (mint)d->view.shape.ndim;
  // GUARD: resolve symbolic (kvar) dims to their bound so a kvar-packed extent
  // can never drive the NumericArray alloc; refuse a runaway count cleanly.
  u64 numel = wl_resolved_dims(d, dims);
  if (numel > THVM_WL_READ_NUMEL_CAP) {
    fprintf(stderr, "tensor_read: refusing a %llu-element read - shape carries "
            "an unresolved / runaway dim (bind the symbolic dim with TKVarSet "
            "first); WolframKernel preserved.\n", (unsigned long long)numel);
    return LIBRARY_FUNCTION_ERROR;
  }
  // A rank-0 (scalar) result - e.g. a full reduce like TDot - has
  // numel 1.  WL's MNumericArray_new mishandles rank 0, so emit a
  // rank-1 length-1 array; the logical scalar shape is recovered via
  // TTensorShape[] and Normal yields a 1-element list.
  if (rank == 0) {
    rank = 1;
    dims[0] = 1;
  }
  // Packed nibble dtypes: collapse to a flat byte count for the
  // NumericArray.  WL reconstructs the logical shape via
  // TTensorShape[]; the byte count = ceil(numel/2).
  if (d->dtype == DT_INT4 || d->dtype == DT_UINT4) {
    rank = 1;
    dims[0] = (mint)dtype_storage_bytes(d->dtype, numel);
  }

  numericarray_data_t t;
  switch (d->dtype) {
    case DT_BOOL:   t = MNumericArray_Type_UBit8;   break;
    case DT_INT8:   t = MNumericArray_Type_Bit8;    break;
    case DT_UINT8:  t = MNumericArray_Type_UBit8;   break;
    case DT_INT16:  t = MNumericArray_Type_Bit16;   break;
    case DT_UINT16: t = MNumericArray_Type_UBit16;  break;
    case DT_INT32:  t = MNumericArray_Type_Bit32;   break;
    case DT_UINT32: t = MNumericArray_Type_UBit32;  break;
    case DT_INT64:  t = MNumericArray_Type_Bit64;   break;
    case DT_UINT64: t = MNumericArray_Type_UBit64;  break;
    case DT_FP32:   t = MNumericArray_Type_Real32;  break;
    case DT_FP64:   t = MNumericArray_Type_Real64;  break;
    // f16 / bf16 ride on raw u16 bytes; the WL surface decodes via
    // TFP16ToReal / TBf16ToReal helpers in Tensor.wl.
    case DT_FP16:
    case DT_BF16:   t = MNumericArray_Type_UBit16;  break;
    // fp8 rides on raw u8 bytes; decoded via TFP8E4M3ToReal etc.
    case DT_FP8E4M3:
    case DT_FP8E5M2: t = MNumericArray_Type_UBit8;  break;
    // int4 / uint4: 2 nibbles per byte, packed.  Read returns the
    // raw byte buffer; WL helpers (TUnpackInt4 etc.) walk the
    // logical numel.  Shape carries the LOGICAL nibble count, so
    // the returned NumericArray has length ceil(numel/2) - callers
    // must reconstruct the source numel from TTensorShape[].
    case DT_INT4:
    case DT_UINT4:   t = MNumericArray_Type_UBit8;  break;
    default:
      fprintf(stderr, "tensor_read: dtype %u (%s) not yet supported\n",
              d->dtype, dtype_name(d->dtype));
      return LIBRARY_FUNCTION_ERROR;
  }

  MNumericArray out;
  libData->numericarrayLibraryFunctions->MNumericArray_new(t, rank, dims, &out);
  void *dst = libData->numericarrayLibraryFunctions->MNumericArray_getData(out);

  // The buffer is sized at the kvar STATIC (hi) extent on every symbolic axis,
  // so an INNER symbolic axis leaves the valid bound region hi-strided - the
  // first `numel` elements are NOT the {S, ..} corner (e.g. a {S,S} mask is a
  // {hi,hi}-strided buffer whose valid {S,S} lives at stride hi, not S).  Only
  // a purely outer-symbolic output ({S} leading, literal-contiguous trailing)
  // is contiguous in its first `numel` elements.  Detect contiguity by
  // comparing the view's strides to the C-order strides the bound dims imply;
  // gather element-by-element through the static strides otherwise.
  u32 nd = d->view.shape.ndim;
  int contiguous = 1;
  {
    i64 expect = 1;  // C-order stride the bound shape would have if packed tight
    for (int i = (int)nd - 1; i >= 0; i--) {
      if (d->view.strides[i] != expect) { contiguous = 0; break; }
      expect *= (i64)dims[i];
    }
  }
  if (contiguous || nd == 0) {
    // Fast path: the bound region is the first `numel` contiguous elements.
    u64 nbytes = dtype_storage_bytes(d->dtype, numel);
    d->backend->buf_read(d->buf_id, dst, nbytes);
  } else {
    // Strided gather: walk the bound index space, reading each element from
    // its static-strided buffer offset.  Read the whole hi-padded buffer once,
    // then scatter the bound corner into the tight NumericArray.  elem-size
    // dtypes only (the symbolic path is f32/f64/int) - nibble dtypes never
    // carry a symbolic dim here.
    u64 esz       = dtype_storage_bytes(d->dtype, 1);
    u64 buf_numel = d->view.numel;
    u8 *full      = (u8 *)malloc((size_t)(buf_numel * esz));
    d->backend->buf_read(d->buf_id, full, buf_numel * esz);
    u8 *out_b     = (u8 *)dst;
    // Iterate the bound shape in C-order; map each multi-index to its static
    // buffer offset via the view strides.
    u32 idx[MAX_DIM] = {0};
    for (u64 lin = 0; lin < numel; lin++) {
      i64 off = 0;
      for (u32 k = 0; k < nd; k++) off += (i64)idx[k] * (i64)d->view.strides[k];
      memcpy(out_b + lin * esz, full + (u64)off * esz, (size_t)esz);
      // increment the mixed-radix counter over the BOUND dims
      for (int k = (int)nd - 1; k >= 0; k--) {
        if (++idx[k] < (u32)dims[k]) break;
        idx[k] = 0;
      }
    }
    free(full);
  }

  MArgument_setMNumericArray(res, wl_reals_or_bits(libData, out));
  return LIBRARY_NO_ERROR;
}

// Build a tensor by *sharing* the bytes of a NumericArray passed in
// with "Shared" passing mode.  The tensor holds the NumericArray alive
// (via MNumericArray_disown on release) and reads its buffer pointer
// directly - zero copy on the CPU backend.
EXTERN_C DLLEXPORT int thvm_wl_tensor_from_na(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;

  numericarray_data_t t       = naf->MNumericArray_getType(na);
  mint                 rank    = naf->MNumericArray_getRank(na);
  mint const          *naDims  = naf->MNumericArray_getDimensions(na);
  mint                 numel   = naf->MNumericArray_getFlattenedLength(na);
  void                *naData  = naf->MNumericArray_getData(na);

  u32 dtype;
  switch (t) {
    case MNumericArray_Type_Real32:  dtype = DT_FP32;   break;
    case MNumericArray_Type_Real64:  dtype = DT_FP64;   break;
    case MNumericArray_Type_Bit8:    dtype = DT_INT8;   break;
    case MNumericArray_Type_UBit8:   dtype = DT_UINT8;  break;
    case MNumericArray_Type_Bit16:   dtype = DT_INT16;  break;
    case MNumericArray_Type_UBit16:  dtype = DT_UINT16; break;
    case MNumericArray_Type_Bit32:   dtype = DT_INT32;  break;
    case MNumericArray_Type_UBit32:  dtype = DT_UINT32; break;
    case MNumericArray_Type_Bit64:   dtype = DT_INT64;  break;
    case MNumericArray_Type_UBit64:  dtype = DT_UINT64; break;
    default:
      fprintf(stderr, "tensor_from_na: unsupported NumericArray type %d\n", (int)t);
      return LIBRARY_FUNCTION_ERROR;
  }

  // Build the TenDesc manually so we can point its buf_id at an
  // external CPU buffer instead of a freshly malloc'd one.
  if (TENS_NEXT >= TENS_CAP) {
    fprintf(stderr, "tensor_from_na: out of descriptor slots\n");
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 id = TENS_NEXT++;
  TenDesc *d = &TENS[id];
  Shape shape;
  shape.ndim = (u32)rank;
  for (mint i = 0; i < rank && i < MAX_DIM; i++) shape.dims[i] = (u32)naDims[i];
  for (mint i = rank; i < MAX_DIM; i++)          shape.dims[i] = 0;
  d->dtype    = dtype;
  d->refcount = 1;
  d->view     = view_create(shape);
  d->backend  = CURRENT_BACKEND;
  u64 nbytes = dtype_storage_bytes(dtype, (u64)numel);
  if (CURRENT_BACKEND == &CPU_BACKEND) {
    // CPU fast path: zero-copy reference into the NumericArray's
    // bytes; release_numeric_array drops the WL handle when the
    // underlying buffer hits refcount 0.
    d->buf_id = cpu_buf_alloc_external(
        naData, nbytes, release_numeric_array, (void *)na);
  } else {
    // Other backends (Metal): allocate + memcpy.  The
    // NumericArray reference is released right after the copy -
    // the data lives in backend-owned storage.
    d->buf_id = CURRENT_BACKEND->buf_alloc(nbytes);
    CURRENT_BACKEND->buf_write(d->buf_id, naData, nbytes);
    libData->numericarrayLibraryFunctions->MNumericArray_disown(na);
  }

  Term term = term_new(0, TAG_TEN, dtype, id);
  MArgument_setInteger(res, (mint)term);
  return LIBRARY_NO_ERROR;
}

// In-place host upload: write a NumericArray's bytes straight into an
// EXISTING buffer's storage, allocating NO new TenDesc / buf_id.  This
// is the fast feed path for per-step training inputs: a fixed input
// tensor is built once, then re-fed every step via this entry, instead
// of churning a fresh tensor_from_na TenDesc + ASSIGN graph per step.
// Mirrors tinygrad's Buffer.copyin -> Allocator._copyin, which writes
// into the existing dest buffer rather than reallocating
// (tinygrad/device.py:205-210 Buffer.copyin: asserts the byte count
// matches + the buffer is allocated, then _copyin into self._buf).
//
// args[0] = dest TenDesc id (a TAG_TEN already holding a buffer).
// args[1] = source NumericArray (Shared passing mode).
// The dtype must map identically and the element count must match; the
// raw bytes are copied via the dest's backend buf_write.  The
// NumericArray is disowned before returning (we copied, we don't retain
// it).  Returns 1 on success.
EXTERN_C DLLEXPORT int thvm_wl_tensor_write_na(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)argc;
  mint                id = MArgument_getInteger(args[0]);
  MNumericArray       na = MArgument_getMNumericArray(args[1]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;

  numericarray_data_t t      = naf->MNumericArray_getType(na);
  mint                numel  = naf->MNumericArray_getFlattenedLength(na);
  void               *naData = naf->MNumericArray_getData(na);

  u32 dtype;
  switch (t) {
    case MNumericArray_Type_Real32:  dtype = DT_FP32;   break;
    case MNumericArray_Type_Real64:  dtype = DT_FP64;   break;
    case MNumericArray_Type_Bit8:    dtype = DT_INT8;   break;
    case MNumericArray_Type_UBit8:   dtype = DT_UINT8;  break;
    case MNumericArray_Type_Bit16:   dtype = DT_INT16;  break;
    case MNumericArray_Type_UBit16:  dtype = DT_UINT16; break;
    case MNumericArray_Type_Bit32:   dtype = DT_INT32;  break;
    case MNumericArray_Type_UBit32:  dtype = DT_UINT32; break;
    case MNumericArray_Type_Bit64:   dtype = DT_INT64;  break;
    case MNumericArray_Type_UBit64:  dtype = DT_UINT64; break;
    default:
      fprintf(stderr, "tensor_write_na: unsupported NumericArray type %d\n", (int)t);
      naf->MNumericArray_disown(na);
      return LIBRARY_FUNCTION_ERROR;
  }

  TenDesc *d = &TENS[id];
  // The dest must hold a real buffer and the source must line up
  // exactly: same logical dtype and element count.  A mismatch means
  // the caller built the dest with a different shape/dtype than the
  // NumericArray it is now feeding, which would scribble past the
  // buffer; refuse rather than corrupt memory.
  if (d->buf_id == 0) {
    fprintf(stderr, "tensor_write_na: dest tensor %lld has no buffer\n", (long long)id);
    naf->MNumericArray_disown(na);
    return LIBRARY_FUNCTION_ERROR;
  }
  if (d->dtype != dtype) {
    fprintf(stderr, "tensor_write_na: dtype mismatch dest=%s src=%s\n",
            dtype_name(d->dtype), dtype_name(dtype));
    naf->MNumericArray_disown(na);
    return LIBRARY_FUNCTION_ERROR;
  }
  if ((u64)numel != (u64)d->view.numel) {
    fprintf(stderr, "tensor_write_na: numel mismatch dest=%llu src=%lld\n",
            (unsigned long long)d->view.numel, (long long)numel);
    naf->MNumericArray_disown(na);
    return LIBRARY_FUNCTION_ERROR;
  }

  u64 nbytes = dtype_storage_bytes(dtype, (u64)numel);
  d->backend->buf_write(d->buf_id, naData, nbytes);
  naf->MNumericArray_disown(na);

  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Host-pinned variant of tensor_from_na: ALWAYS builds the tensor on
// CPU_BACKEND via the zero-copy external-buffer path, regardless of
// CURRENT_BACKEND.  Used by the lazy device-transfer lift (NN.wl
// TFromNet token-LM): weights stay resident as CPU host leaves and a
// UOP_COPY node uploads them to the realize backend lazily.  Mirror of
// the CPU branch of thvm_wl_tensor_from_na; the non-CPU eager
// alloc+memcpy branch is intentionally omitted.
EXTERN_C DLLEXPORT int thvm_wl_tensor_from_na_host(WolframLibraryData libData, mint argc,
                                                   MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;

  numericarray_data_t t       = naf->MNumericArray_getType(na);
  mint                 rank    = naf->MNumericArray_getRank(na);
  mint const          *naDims  = naf->MNumericArray_getDimensions(na);
  mint                 numel   = naf->MNumericArray_getFlattenedLength(na);
  void                *naData  = naf->MNumericArray_getData(na);

  u32 dtype;
  switch (t) {
    case MNumericArray_Type_Real32:  dtype = DT_FP32;   break;
    case MNumericArray_Type_Real64:  dtype = DT_FP64;   break;
    case MNumericArray_Type_Bit8:    dtype = DT_INT8;   break;
    case MNumericArray_Type_UBit8:   dtype = DT_UINT8;  break;
    case MNumericArray_Type_Bit16:   dtype = DT_INT16;  break;
    case MNumericArray_Type_UBit16:  dtype = DT_UINT16; break;
    case MNumericArray_Type_Bit32:   dtype = DT_INT32;  break;
    case MNumericArray_Type_UBit32:  dtype = DT_UINT32; break;
    case MNumericArray_Type_Bit64:   dtype = DT_INT64;  break;
    case MNumericArray_Type_UBit64:  dtype = DT_UINT64; break;
    default:
      fprintf(stderr, "tensor_from_na_host: unsupported NumericArray type %d\n", (int)t);
      return LIBRARY_FUNCTION_ERROR;
  }

  if (TENS_NEXT >= TENS_CAP) {
    fprintf(stderr, "tensor_from_na_host: out of descriptor slots\n");
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 id = TENS_NEXT++;
  TenDesc *d = &TENS[id];
  Shape shape;
  shape.ndim = (u32)rank;
  for (mint i = 0; i < rank && i < MAX_DIM; i++) shape.dims[i] = (u32)naDims[i];
  for (mint i = rank; i < MAX_DIM; i++)          shape.dims[i] = 0;
  d->dtype    = dtype;
  d->refcount = 1;
  d->view     = view_create(shape);
  // Force CPU residency + zero-copy external buffer regardless of the
  // active backend; the upload (if any) is deferred to UOP_COPY.
  d->backend  = &CPU_BACKEND;
  u64 nbytes  = dtype_storage_bytes(dtype, (u64)numel);
  d->buf_id   = cpu_buf_alloc_external(
      naData, nbytes, release_numeric_array, (void *)na);

  Term term = term_new(0, TAG_TEN, dtype, id);
  MArgument_setInteger(res, (mint)term);
  return LIBRARY_NO_ERROR;
}

// Variant of tensor_from_na that overrides the inferred dtype from
// the NumericArray type and accepts an explicit logical shape.
// Used by f16 / bf16 / fp8 / int4 / uint4 where the WL surface
// carries the bytes in a generic Unsigned* NumericArray and the
// dtype tag is supplied separately.  For packed nibble dtypes the
// NumericArray has shape = ceil(numel/2) bytes (1D) but the logical
// shape is multi-dimensional and must be passed via shape_arg.
EXTERN_C DLLEXPORT int thvm_wl_tensor_from_na_typed(WolframLibraryData libData, mint argc,
                                                    MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint dtype_arg   = MArgument_getInteger(args[1]);
  MTensor sh       = MArgument_getMTensor(args[2]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;

  mint *shape_dims  = libData->MTensor_getIntegerData(sh);
  mint  shape_rank  = libData->MTensor_getFlattenedLength(sh);
  void *naData      = naf->MNumericArray_getData(na);
  u32   dtype       = (u32)dtype_arg;

  if (TENS_NEXT >= TENS_CAP) {
    fprintf(stderr, "tensor_from_na_typed: out of descriptor slots\n");
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 id = TENS_NEXT++;
  TenDesc *d = &TENS[id];
  Shape shape;
  shape.ndim = (u32)shape_rank;
  for (mint i = 0; i < shape_rank && i < MAX_DIM; i++) shape.dims[i] = (u32)shape_dims[i];
  for (mint i = shape_rank; i < MAX_DIM; i++)          shape.dims[i] = 0;
  d->dtype    = dtype;
  d->refcount = 1;
  d->view     = view_create(shape);
  d->backend  = CURRENT_BACKEND;
  u64 nbytes  = dtype_storage_bytes(dtype, d->view.numel);
  if (CURRENT_BACKEND == &CPU_BACKEND) {
    d->buf_id = cpu_buf_alloc_external(
        naData, nbytes, release_numeric_array, (void *)na);
  } else {
    d->buf_id = CURRENT_BACKEND->buf_alloc(nbytes);
    CURRENT_BACKEND->buf_write(d->buf_id, naData, nbytes);
    libData->numericarrayLibraryFunctions->MNumericArray_disown(na);
  }
  Term term = term_new(0, TAG_TEN, dtype, id);
  MArgument_setInteger(res, (mint)term);
  return LIBRARY_NO_ERROR;
}

// Lazy mmap-backed disk tensor: map [byte_offset, byte_offset + nbytes)
// of `path` read-only and wrap it as a CPU TAG_TEN of the given dtype +
// shape, via the runtime's thvm_tensor_mmap (src/tensor/mmap.c).  This is
// the WL surface for tinygrad's DISK device; TSafeTensorLoad builds one of
// these per tensor at its data_offset, so a .safetensors file's weights
// are paged in on demand rather than read up front.  The mapping is
// munmap'd when the tensor's buffer refcount drops to zero.
//
// args[0] = path (UTF8String), args[1] = byte_offset, args[2] = nbytes,
// args[3] = dtype code (DT_*), args[4] = shape (Integer MTensor).
EXTERN_C DLLEXPORT int thvm_wl_tensor_mmap(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  char *path        = MArgument_getUTF8String(args[0]);
  mint  byte_offset = MArgument_getInteger(args[1]);
  mint  nbytes      = MArgument_getInteger(args[2]);
  mint  dtype_arg   = MArgument_getInteger(args[3]);
  MTensor sh        = MArgument_getMTensor(args[4]);

  mint *shape_dims = libData->MTensor_getIntegerData(sh);
  mint  shape_rank = libData->MTensor_getFlattenedLength(sh);

  u32 dims[MAX_DIM];
  u32 ndim = (shape_rank < (mint)MAX_DIM) ? (u32)shape_rank : (u32)MAX_DIM;
  for (u32 i = 0u; i < ndim; i++) dims[i] = (u32)shape_dims[i];

  Term term = thvm_tensor_mmap(path, (u64)byte_offset, (u64)nbytes,
                               (u32)dtype_arg, ndim, dims);
  libData->UTF8String_disown(path);
  if (term == 0) return LIBRARY_FUNCTION_ERROR;
  MArgument_setInteger(res, (mint)term);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_shape(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint     id = MArgument_getInteger(args[0]);
  TenDesc *d  = &TENS[id];
  mint n      = (mint)d->view.shape.ndim;
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, &n, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  // Resolve symbolic (kvar) dims to their bound so TTensorShape never reports
  // a kvar-packed 2^31-ish extent (which downstream Times@@shape would blow up).
  for (mint i = 0; i < n; i++) dst[i] = (mint)kvar_extent_runtime(d->view.shape.dims[i]);
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_refcount(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)TENS[id].refcount);
  return LIBRARY_NO_ERROR;
}

// grad-leaf mark: INTERNAL mechanism (the TenDesc.requires_grad field),
// NOT a user-facing flag.  Both frontends auto-mark every in-scope float
// leaf right before the grad walk (WL TGrad / Python backward) and unmark
// after - tinygrad spec: no requires_grad anywhere; .grad flows to every
// reachable float leaf, and the optimizer's param list decides what
// updates.  Consulted by uop_grad's leaf rule (grad_leaf_sup target==0).
EXTERN_C DLLEXPORT int thvm_wl_tensor_set_requires_grad(WolframLibraryData libData,
                                                         mint argc,
                                                         MArgument *args,
                                                         MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  mint on = MArgument_getInteger(args[1]);
  if (id <= 0 || (u32)id >= TENS_NEXT) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  int was = (int)TENS[id].requires_grad;
  int now = on ? 1 : 0;
  TENS[id].requires_grad = (u8)now;
  if (now && !was) grad_req_ncount_inc();
  else if (was && !now) grad_req_ncount_dec();
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_requires_grad(WolframLibraryData libData,
                                                     mint argc,
                                                     MArgument *args,
                                                     MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  mint v  = (id > 0 && (u32)id < TENS_NEXT) ? (mint)TENS[id].requires_grad : 0;
  MArgument_setInteger(res, v);
  return LIBRARY_NO_ERROR;
}

// TenDesc.grad accessors: read the chain-rule accumulator (populated
// by grad_leaf_sup's target==0 path when requires_grad==1) and clear
// it.  Returned Term is lazy - caller wraps with TTerm and realizes.
EXTERN_C DLLEXPORT int thvm_wl_tensor_grad(WolframLibraryData libData,
                                            mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  mint v  = (id > 0 && (u32)id < TENS_NEXT) ? (mint)TENS[id].grad : 0;
  MArgument_setInteger(res, v);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tensor_clear_grad(WolframLibraryData libData,
                                                  mint argc,
                                                  MArgument *args,
                                                  MArgument res) {
  (void)libData; (void)argc;
  mint id = MArgument_getInteger(args[0]);
  if (id <= 0 || (u32)id >= TENS_NEXT) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  TENS[id].grad = 0;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Stream a disk-mmap weight OUT of resident memory after a block retires.
// args[0] = a weight Term (TAG_TEN over a disk-mmap CPU buffer).  Two drops:
//   1. release its Metal zero-copy wrap (the borrowed MTLBuffer that aliased
//      the weight's mmap pages - thvm_kernel_input_drop_wrap), so the wrapped
//      pages stop being held resident by the GPU and the wrapper object is
//      freed (the per-realize rollback skips borrowed slots, so without this
//      one wrap per block would accumulate for the whole model);
//   2. MADV_DONTNEED the underlying disk mapping (thvm_disk_buf_dontneed), so
//      the faulted-in weight pages leave RSS.  The mmap stays valid (file-
//      backed PROT_READ), so a later use re-faults + re-wraps fresh.
// Together this is the per-block streaming reclaim: only the ACTIVE block's
// weights stay resident.  No-op for a non-disk / non-wrapped weight.  Returns
// 1.
EXTERN_C DLLEXPORT int thvm_wl_disk_drop_weight(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  if (term_tag(t) == TAG_TEN) {
    u32 tid = (u32)term_val(t);
    if (tid != 0 && tid < TENS_NEXT) {
      thvm_kernel_input_drop_wrap(tid);       // free the Metal borrowed wrap
      thvm_disk_buf_dontneed(TENS[tid].buf_id);  // drop the disk pages from RSS
    }
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Background fault-in of a disk-mmap weight's pages into THIS process (the
// inverse of thvm_wl_disk_drop_weight).  args[0] = a weight Term (TAG_TEN over
// a disk-mmap CPU buffer).  Spawns a detached thread that touches one byte per
// page across the weight's mapping so the OS faults every page resident, then
// returns at once.  The FLUX session warms the transformer weights with this
// during STAGE 1 (Qwen encode), while the transformer is idle, so its ~3 GB
// minor fault overlaps the Qwen compute instead of stalling the STAGE-2
// velocity sample's first matmul.  No-op for a non-disk / non-mapped weight.
// Returns 1.
EXTERN_C DLLEXPORT int thvm_wl_disk_warm_async(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  if (term_tag(t) == TAG_TEN) {
    u32 tid = (u32)term_val(t);
    if (tid != 0 && tid < TENS_NEXT) {
      thvm_disk_buf_warm_async(TENS[tid].buf_id);
    }
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Kick off a detached background read() of a whole safetensors file so its
// bytes land in the OS page cache before the zero-copy wrap's fault-in loop
// (src/backend/metal/_.m) touches them at the first matmul.  The FLUX session
// calls this for the transformer / Qwen / VAE files at build start: the ~6 s
// of SSD read then overlaps the JIT capture instead of stalling serially
// inside the first forward.  Best-effort (returns 1 always); see
// thvm_file_prefetch_async.  args[0] = path (UTF8String).
EXTERN_C DLLEXPORT int thvm_wl_file_prefetch_async(WolframLibraryData libData,
                                                   mint argc, MArgument *args,
                                                   MArgument res) {
  (void)argc;
  char *path = MArgument_getUTF8String(args[0]);
  thvm_file_prefetch_async(path);
  libData->UTF8String_disown(path);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// Debug-only: dump View internals for a TenDesc as a flat integer
// MTensor: {ndim, dims..., strides..., offset, contiguous, nviews,
// buf_id, producer_kid}.  Gated on THVM_WL_TENSOR_VIEW_DEBUG so it
// no-ops in production (returns a single -1 element when the env is
// unset).  Used to isolate output-view stride bugs from kernel-body
// bugs without rebuilding the dylib for every probe.
EXTERN_C DLLEXPORT int thvm_wl_tensor_view_debug(WolframLibraryData libData,
                                                 mint argc, MArgument *args,
                                                 MArgument res) {
  (void)argc;
  mint id = MArgument_getInteger(args[0]);
  if (getenv("THVM_WL_TENSOR_VIEW_DEBUG") == NULL) {
    mint one = 1;
    MTensor out;
    libData->MTensor_new(MType_Integer, 1, &one, &out);
    libData->MTensor_getIntegerData(out)[0] = -1;
    MArgument_setMTensor(res, out);
    return LIBRARY_NO_ERROR;
  }
  if (id <= 0 || (u32)id >= TENS_NEXT) {
    mint one = 1;
    MTensor out;
    libData->MTensor_new(MType_Integer, 1, &one, &out);
    libData->MTensor_getIntegerData(out)[0] = -2;
    MArgument_setMTensor(res, out);
    return LIBRARY_NO_ERROR;
  }
  TenDesc const *d = &TENS[id];
  u32 ndim = d->view.shape.ndim;
  mint n = 1 + ndim + ndim + 1 + 1 + 1 + 1 + 1;
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, &n, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  mint k = 0;
  dst[k++] = (mint)ndim;
  for (u32 i = 0; i < ndim; i++) dst[k++] = (mint)d->view.shape.dims[i];
  for (u32 i = 0; i < ndim; i++) dst[k++] = (mint)d->view.strides[i];
  dst[k++] = (mint)d->view.offset;
  dst[k++] = (mint)d->view.contiguous;
  dst[k++] = (mint)d->nviews;
  dst[k++] = (mint)d->buf_id;
  dst[k++] = (mint)d->producer_kid;
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// === UOp graph constructors ===
// Each returns a packed TAG_UOP term.  Shape / axis args come in as
// integer MTensors where relevant.

EXTERN_C DLLEXPORT int thvm_wl_uop_const(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint    dtype = MArgument_getInteger(args[0]);
  mreal   value = MArgument_getReal   (args[1]);
  u32 bits;
  if (uop_const_dtype_wide((u32)dtype)) {
    // A 64-bit integer keeps every bit a Real64 carries (2^53).
    Term w = uop_const64((u32)dtype, value >= 0 ? (u64)value : (u64)(i64)value);
    MArgument_setInteger(res, (mint)w);
    return LIBRARY_NO_ERROR;
  }
  if (dtype_is_float((u32)dtype)) {
    // UOP_CONST stores its payload in a u32 ext slot, so all float
    // constants pass through an f32 intermediate at materialize
    // time.  For DT_FP64 inputs outside f32 range, the WL caller
    // can fall back to a typed tensor (TTensorCreate from a Real64
    // NumericArray).
    f32 v = (f32)value;
    memcpy(&bits, &v, sizeof(bits));
  } else {
    bits = (u32)(i32)value;
  }
  Term r = uop_const((u32)dtype, bits);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Convert a packed UnsignedInteger16 NumericArray (raw f16 bytes) to
// a Real32 one.  Used by Tensor.wl's TFP16ToReal helper when reading
// f16 tensors back through the bridge.
EXTERN_C DLLEXPORT int thvm_wl_fp16_unpack(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint dtype_code  = MArgument_getInteger(args[1]);   // DT_FP16 or DT_BF16
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  mint n = naf->MNumericArray_getFlattenedLength(na);
  u16 *src = (u16 *)naf->MNumericArray_getData(na);
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Real32, 1, &n, &out);
  u32 *dst = (u32 *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < n; i++) {
    f32 v = (dtype_code == DT_BF16) ? bf16_to_f32(src[i]) : fp16_to_f32(src[i]);
    memcpy(&dst[i], &v, sizeof(v));
  }
  MArgument_setMNumericArray(res, wl_reals_or_bits(libData, out));
  return LIBRARY_NO_ERROR;
}

// Pack a list of Integers (-8..7 for int4, 0..15 for uint4) into a
// UnsignedInteger8 NumericArray of packed nibbles.  Inverse unpacks
// back to a list of Integers (sign-extended for int4).  Logical
// numel is implicit in the source list length; storage byte count
// = ceil(numel/2).
EXTERN_C DLLEXPORT int thvm_wl_int4_pack(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)argc;
  MTensor data    = MArgument_getMTensor(args[0]);
  mint dtype_code = MArgument_getInteger(args[1]);
  mint n          = libData->MTensor_getFlattenedLength(data);
  mint *src       = libData->MTensor_getIntegerData(data);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  mint nbytes     = (n + 1) / 2;
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_UBit8, 1, &nbytes, &out);
  u8 *dst = (u8 *)naf->MNumericArray_getData(out);
  if (dtype_code == DT_INT4) {
    i8 *tmp = (i8 *)malloc((size_t)n);
    for (mint i = 0; i < n; i++) tmp[i] = (i8)src[i];
    pack_int4(dst, tmp, (u32)n);
    free(tmp);
  } else {
    u8 *tmp = (u8 *)malloc((size_t)n);
    for (mint i = 0; i < n; i++) tmp[i] = (u8)src[i];
    pack_uint4(dst, tmp, (u32)n);
    free(tmp);
  }
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_int4_unpack(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint dtype_code  = MArgument_getInteger(args[1]);
  mint logical_n   = MArgument_getInteger(args[2]);   // logical nibble count
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  u8 *src = (u8 *)naf->MNumericArray_getData(na);
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, &logical_n, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  if (dtype_code == DT_INT4) {
    i8 *tmp = (i8 *)malloc((size_t)logical_n);
    unpack_int4(tmp, src, (u32)logical_n);
    for (mint i = 0; i < logical_n; i++) dst[i] = (mint)tmp[i];
    free(tmp);
  } else {
    u8 *tmp = (u8 *)malloc((size_t)logical_n);
    unpack_uint4(tmp, src, (u32)logical_n);
    for (mint i = 0; i < logical_n; i++) dst[i] = (mint)tmp[i];
    free(tmp);
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Pack a Real list into a UnsignedInteger8 NumericArray of raw fp8
// bytes; inverse below.  dtype_code argument selects e4m3 / e5m2.
EXTERN_C DLLEXPORT int thvm_wl_fp8_pack(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)argc;
  MTensor data    = MArgument_getMTensor(args[0]);
  mint dtype_code = MArgument_getInteger(args[1]);
  mint n          = libData->MTensor_getFlattenedLength(data);
  double *src     = libData->MTensor_getRealData(data);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_UBit8, 1, &n, &out);
  u8 *dst = (u8 *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < n; i++) {
    f32 v = (f32)src[i];
    dst[i] = (dtype_code == DT_FP8E5M2) ? f32_to_fp8e5m2(v) : f32_to_fp8e4m3(v);
  }
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_fp8_unpack(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)argc;
  MNumericArray na = MArgument_getMNumericArray(args[0]);
  mint dtype_code  = MArgument_getInteger(args[1]);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  mint n  = naf->MNumericArray_getFlattenedLength(na);
  u8 *src = (u8 *)naf->MNumericArray_getData(na);
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_Real32, 1, &n, &out);
  u32 *dst = (u32 *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < n; i++) {
    f32 v = (dtype_code == DT_FP8E5M2) ? fp8e5m2_to_f32(src[i]) : fp8e4m3_to_f32(src[i]);
    memcpy(&dst[i], &v, sizeof(v));
  }
  MArgument_setMNumericArray(res, wl_reals_or_bits(libData, out));
  return LIBRARY_NO_ERROR;
}

// Pack a Real list into a UnsignedInteger16 NumericArray of raw f16
// or bf16 bytes.  Inverse of thvm_wl_fp16_unpack.
EXTERN_C DLLEXPORT int thvm_wl_fp16_pack(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)argc;
  MTensor data    = MArgument_getMTensor(args[0]);
  mint dtype_code = MArgument_getInteger(args[1]);
  mint n          = libData->MTensor_getFlattenedLength(data);
  double *src     = libData->MTensor_getRealData(data);
  const struct st_WolframNumericArrayLibrary_Functions *naf
      = libData->numericarrayLibraryFunctions;
  MNumericArray out;
  naf->MNumericArray_new(MNumericArray_Type_UBit16, 1, &n, &out);
  u16 *dst = (u16 *)naf->MNumericArray_getData(out);
  for (mint i = 0; i < n; i++) {
    f32 v = (f32)src[i];
    dst[i] = (dtype_code == DT_BF16) ? f32_to_bf16(v) : f32_to_fp16(v);
  }
  MArgument_setMNumericArray(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_cast(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src        = (Term)MArgument_getInteger(args[0]);
  mint dst_dtype  = MArgument_getInteger(args[1]);
  Term r = uop_cast(src, (u32)dst_dtype);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_bitcast(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src        = (Term)MArgument_getInteger(args[0]);
  mint dst_dtype  = MArgument_getInteger(args[1]);
  Term r = uop_bitcast(src, (u32)dst_dtype);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_unary(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint op  = MArgument_getInteger(args[0]);
  Term src = (Term)MArgument_getInteger(args[1]);
  Term r = uop_unary((u32)op, src);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_load(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src = (Term)MArgument_getInteger(args[0]);
  Term r = uop_load(src);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_copy(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src = (Term)MArgument_getInteger(args[0]);
  // args[1] = explicit target device (THVM_DEV_*), or -1 for the generic
  // realize-backend COPY.
  i32  dev = (i32)MArgument_getInteger(args[1]);
  Term r = uop_copy_dev(src, dev);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Move a graph to a device by COPYing every tensor leaf, so the whole forward
// COMPUTES on that device (not just its result).  Backs TToDevice.
EXTERN_C DLLEXPORT int thvm_wl_uop_to_device(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src = (Term)MArgument_getInteger(args[0]);
  i32  dev = (i32)MArgument_getInteger(args[1]);
  Term r = uop_to_device_leaves(src, dev);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Device of a term (THVM_DEV_*), -1 = unknown/default.  Backs TDevice.
EXTERN_C DLLEXPORT int thvm_wl_term_device(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_device_in(t));
  return LIBRARY_NO_ERROR;
}

static u64 wl_shape_numel(const Shape *s) {
  u64 n = 1;
  for (u32 i = 0; i < s->ndim; i++) {
    n *= s->dims[i];
  }
  return n;
}

// The operands of an elementwise operation broadcast to one shape.  An unshapeable operand
// (a lambda-bound VAR) has nothing to check yet; materialize checks it once it is bound.
static int wl_elementwise_ok(Term a, Term b) {
  Shape sa = {0}, sb = {0}, out;
  if (!term_shape_in(a, 0, &sa) || !term_shape_in(b, 0, &sb)) {
    return 1;
  }
  return shape_broadcast2(&sa, &sb, &out);
}

EXTERN_C DLLEXPORT int thvm_wl_uop_binary(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint op = MArgument_getInteger(args[0]);
  Term a  = (Term)MArgument_getInteger(args[1]);
  Term b  = (Term)MArgument_getInteger(args[2]);
  if (!wl_elementwise_ok(a, b)) {
    return LIBRARY_DIMENSION_ERROR;
  }
  Term r = uop_binary((u32)op, a, b);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_reduce(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint kind = MArgument_getInteger(args[0]);
  mint axis = MArgument_getInteger(args[1]);
  Term src  = (Term)MArgument_getInteger(args[2]);
  Term r = uop_reduce((u32)kind, (u32)axis, src);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Shared helper for the movement ops: packs an MTensor of dim
// integers into a C u32 array, calls the supplied constructor,
// returns the packed term.
typedef Term (*uop_move_ctor)(Term src, u32 ndim, const u32 *dims);

// The movement ops' argument checks, against the source's shape when it is known: a reshape
// keeps the element count, a permute is a permutation of the source's axes, an expand of a
// single element goes to any shape, and otherwise the target aligns with the source on the
// right (leading axes may be new) and only grows its size-1 axes.
// Each would otherwise index past a buffer.
enum { WL_MOVE_RESHAPE, WL_MOVE_PERMUTE, WL_MOVE_EXPAND };

static int wl_movement_ok(int kind, Term src, u32 n, const u32 *dims) {
  Shape s = {0};
  if (!term_shape_in(src, 0, &s)) {
    return 1;
  }
  switch (kind) {
    case WL_MOVE_RESHAPE: {
      u64 m = 1;
      for (u32 i = 0; i < n; i++) {
        m *= dims[i];
      }
      return m == wl_shape_numel(&s);
    }
    case WL_MOVE_PERMUTE: {
      u32 seen[MAX_DIM] = {0};
      if (n != s.ndim) {
        return 0;
      }
      for (u32 i = 0; i < n; i++) {
        if (dims[i] >= n || seen[dims[i]]) {
          return 0;
        }
        seen[dims[i]] = 1;
      }
      return 1;
    }
    case WL_MOVE_EXPAND: {
      if (wl_shape_numel(&s) == 1) {
        return 1;
      }
      if (n < s.ndim) {
        return 0;
      }
      for (u32 i = 0; i < s.ndim; i++) {
        u32 want = dims[n - s.ndim + i];
        if (s.dims[i] != want && s.dims[i] != 1) {
          return 0;
        }
      }
      return 1;
    }
  }
  return 1;
}

static int movement_op_shared(WolframLibraryData libData, MArgument *args,
                              MArgument res, uop_move_ctor ctor, int kind) {
  Term     src  = (Term)MArgument_getInteger(args[0]);
  MTensor  dims = MArgument_getMTensor(args[1]);
  mint     n    = libData->MTensor_getFlattenedLength(dims);
  mint    *raw  = libData->MTensor_getIntegerData(dims);
  u32      buf[2 * MAX_DIM];
  if (n > MAX_DIM) {
    return LIBRARY_DIMENSION_ERROR;
  }
  if (!wl_u32s(raw, n, buf) || (kind != WL_MOVE_PERMUTE && shape_numel_wide((u32)n, buf) >= KVAR_BASE)
      || !wl_movement_ok(kind, src, (u32)n, buf)) {
    return LIBRARY_DIMENSION_ERROR;
  }
  Term r = ctor(src, (u32)n, buf);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_reshape(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  return movement_op_shared(libData, args, res, uop_reshape, WL_MOVE_RESHAPE);
}

EXTERN_C DLLEXPORT int thvm_wl_uop_permute(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  return movement_op_shared(libData, args, res, uop_permute, WL_MOVE_PERMUTE);
}

EXTERN_C DLLEXPORT int thvm_wl_uop_expand(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)argc;
  return movement_op_shared(libData, args, res, uop_expand, WL_MOVE_EXPAND);
}

// PAD/SHRINK use 2*ndim entries (begin, end pairs per axis).
static int pad_shrink_shared(WolframLibraryData libData, MArgument *args,
                             MArgument res, uop_move_ctor ctor) {
  Term     src = (Term)MArgument_getInteger(args[0]);
  MTensor  be  = MArgument_getMTensor(args[1]);
  mint     n   = libData->MTensor_getFlattenedLength(be);
  mint    *raw = libData->MTensor_getIntegerData(be);
  u32      buf[2 * MAX_DIM];
  if (n > (mint)(2 * MAX_DIM) || !wl_u32s(raw, n, buf)) {
    return LIBRARY_DIMENSION_ERROR;
  }
  Term r = ctor(src, (u32)(n / 2), buf);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_pad(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)argc;
  return pad_shrink_shared(libData, args, res, uop_pad);
}

EXTERN_C DLLEXPORT int thvm_wl_uop_shrink(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)argc;
  return pad_shrink_shared(libData, args, res, uop_shrink);
}

EXTERN_C DLLEXPORT int thvm_wl_uop_flip(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term src  = (Term)MArgument_getInteger(args[0]);
  mint mask = MArgument_getInteger(args[1]);
  Term r = uop_flip(src, (u32)mask);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// The src/nn ops (nn_call): {op, {terms}, {ints}, {reals}} -> the result term.
// A term 0 is an absent bias or weight; each tensor's shape and dtype come from
// its graph.  A failed op is a LibraryFunctionError.
EXTERN_C DLLEXPORT int thvm_wl_nn(WolframLibraryData libData, mint argc, MArgument *args,
                                  MArgument res) {
  (void)argc;
  MTensor tt = MArgument_getMTensor(args[1]), it = MArgument_getMTensor(args[2]);
  MTensor rt = MArgument_getMTensor(args[3]);
  mint nt = libData->MTensor_getFlattenedLength(tt), ni = libData->MTensor_getFlattenedLength(it);
  mint nr = libData->MTensor_getFlattenedLength(rt);
  if (nt > 8 || ni > 64 || nr > 8) {
    return LIBRARY_FUNCTION_ERROR;
  }
  mint const *traw = libData->MTensor_getIntegerData(tt), *iraw = libData->MTensor_getIntegerData(it);
  mreal const *rraw = libData->MTensor_getRealData(rt);
  Tensor t[8];
  i32 ia[64];
  double ra[8];
  for (mint i = 0; i < nt; i++) {
    t[i] = (Tensor){(Term)traw[i], DT_FP32, {0, {0}}};
    if (t[i].t != 0 && (!term_shape_in(t[i].t, 0, &t[i].shape)
                        || !term_dtype_in(t[i].t, 0, &t[i].dtype))) {
      return LIBRARY_FUNCTION_ERROR;
    }
  }
  for (mint i = 0; i < ni; i++) {
    if (iraw[i] < INT32_MIN || iraw[i] > (mint)UINT32_MAX) {
      return LIBRARY_FUNCTION_ERROR;
    }
    ia[i] = (i32)iraw[i];
  }
  for (mint i = 0; i < nr; i++) {
    ra[i] = (double)rraw[i];
  }
  Tensor r = nn_call((u32)MArgument_getInteger(args[0]), t, (u32)nt, ia, (u32)ni, ra, (u32)nr);
  if (r.t == 0) {
    return LIBRARY_FUNCTION_ERROR;
  }
  MArgument_setInteger(res, (mint)r.t);
  return LIBRARY_NO_ERROR;
}

// An NN_OP_* id by its name ("conv2d", ...).
EXTERN_C DLLEXPORT int thvm_wl_nn_op(WolframLibraryData libData, mint argc, MArgument *args,
                                     MArgument res) {
  (void)argc;
  char *name = MArgument_getUTF8String(args[0]);
  MArgument_setInteger(res, (mint)nn_op_id(name));
  libData->UTF8String_disown(name);
  return LIBRARY_NO_ERROR;
}

// Builds the dup-like GRAD pair: heap cell holds [y, gy]; the returned
// Term is the BWD projection (TAG_DP1 + DUP_GRAD_FLAG).  WL pairs it
// with a FWD projection (TAG_DP0) at the same cell loc via packTerm.
EXTERN_C DLLEXPORT int thvm_wl_uop_grad(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term y  = (Term)MArgument_getInteger(args[0]);
  Term gy = (Term)MArgument_getInteger(args[1]);
  Term r  = uop_grad(y, gy);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_fwd(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term y  = (Term)MArgument_getInteger(args[0]);
  Term gy = (Term)MArgument_getInteger(args[1]);
  Term r  = uop_fwd(y, gy);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Same as thvm_wl_uop_grad but with an explicit `target` Term.
// When non-zero, the chain rule's leaf-handler does direct
// tid-equality match against target (returning gy on match, scalar
// zero on mismatch) without needing the WL DUP nest.  Used by
// TGrad when the target is a TVAR (lambda-bound variable) so leaf
// tids aren't statically known at WL construction time.
EXTERN_C DLLEXPORT int thvm_wl_uop_grad_with_target(WolframLibraryData libData,
                                                    mint argc,
                                                    MArgument *args,
                                                    MArgument res) {
  (void)libData; (void)argc;
  Term y      = (Term)MArgument_getInteger(args[0]);
  Term gy     = (Term)MArgument_getInteger(args[1]);
  Term target = (Term)MArgument_getInteger(args[2]);
  Term r      = uop_grad_with_target(y, gy, target);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// TAG_CTR accessors: thvm_wl_term_ctr_n(t) -> arity, and
// thvm_wl_term_ctr_at(t, i) -> i-th child Term (0 if out-of-range).
EXTERN_C DLLEXPORT int thvm_wl_term_ctr_n(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)term_ctr_n(t));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_ctr_at(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  mint i = MArgument_getInteger(args[1]);
  MArgument_setInteger(res, (mint)term_ctr_at(t, (u32)i));
  return LIBRARY_NO_ERROR;
}

// Direct materialize: runs the schedule + kernelize + linearize pass
// immediately and returns the scheduled DAG term.  Fires no kernels
// (that happens in TWnf via the interact_kernel rule in commit 4).
EXTERN_C DLLEXPORT int thvm_wl_materialize(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  THVM_WL_RECOVER(materialize);
  Term t = (Term)MArgument_getInteger(args[0]);
  // As a realize does (thvm_gc_low_space): the scheduler's scratch arrays span
  // HEAP_NEXT, so live cells a prover collection left high come back low first.
  t = thvm_realize_low_space(t);
  Term r = thvm_materialize(t);
  MArgument_setInteger(res, (mint)r);
  THVM_WL_DONE();
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_realize(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  THVM_WL_RECOVER(realize);
  Term t = (Term)MArgument_getInteger(args[0]);
  Term r = thvm_realize(t);
  MArgument_setInteger(res, (mint)r);
  THVM_WL_DONE();
  return LIBRARY_NO_ERROR;
}

// Bundle a list of independent root Terms (passed as an Integer
// MTensor of packed Term values) into a TAG_CTR and dispatch through
// thvm_realize_many so they share one materialize pass / pool
// boundary.  Used by TAdam to fire all per-param ASSIGNs in one go;
// without this every param's TRealize re-walks the whole gradient
// chain and emits ~5K kernel slots per step on LeNet.  Returns 0 when
// the roots' assigns form a cycle; thvm_wl_realize_error says why.
EXTERN_C DLLEXPORT int thvm_wl_realize_many(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)argc;
  MTensor t = MArgument_getMTensor(args[0]);
  mint n    = libData->MTensor_getFlattenedLength(t);
  const mint *data = libData->MTensor_getIntegerData(t);
  if (n <= 0) { MArgument_setInteger(res, 0); return LIBRARY_NO_ERROR; }
  Term *children = (Term *)malloc((size_t)n * sizeof(Term));
  if (children == NULL) return LIBRARY_MEMORY_ERROR;
  for (mint i = 0; i < n; i++) children[i] = (Term)data[i];
  THVM_WL_RECOVER(realize_many);
  Term ctr = term_new_ctr(0, children, (u32)n);
  free(children);
  Term r   = thvm_realize_many(ctr);
  MArgument_setInteger(res, (mint)r);
  THVM_WL_DONE();
  return LIBRARY_NO_ERROR;
}

// Why the last TRealize returned 0 ("" when it did not fail).
EXTERN_C DLLEXPORT int thvm_wl_realize_error(WolframLibraryData libData,
                                             mint argc, MArgument *args,
                                             MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setUTF8String(res, (char *)thvm_realize_error());
  return LIBRARY_NO_ERROR;
}

// Why device args[0] (THVM_DEV_*) cannot compute, starting its backend if need be; "" when it can.
EXTERN_C DLLEXPORT int thvm_wl_device_unavailable(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  (void)libData; (void)argc;
  MArgument_setUTF8String(res, (char *)backend_unavailable_reason((i32)MArgument_getInteger(args[0])));
  return LIBRARY_NO_ERROR;
}

// Expose kernel-entry introspection for tests.
EXTERN_C DLLEXPORT int thvm_wl_kernel_count(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)KERNELS_NEXT);
  return LIBRARY_NO_ERROR;
}

// Register a raw custom-kernel program (kernel_emit_custom_program) and
// return the fresh kid, 0 on validation failure.  Backs the WL
// TKernel[<|"Program" -> ...|>][buffers...] surface.
//   args[0] = entry-point name (UTF8String)
//   args[1] = raw source (UTF8String; C for the CPU backend, CUDA-C
//             for CUDA - the arguments' backend picks the compiler)
//   args[2] = grid dims  (Integer MTensor, up to 3 entries)
//   args[3] = block dims (Integer MTensor, up to 3 entries)
//   args[4] = ordered argument tids (Integer MTensor of TenDesc ids)
//   args[5] = written argument slots, 0-based (Integer MTensor)
//   args[6] = dynamic shared-memory bytes (Integer; CUDA only)
EXTERN_C DLLEXPORT int thvm_wl_kernel_emit_program(WolframLibraryData libData,
                                                   mint argc, MArgument *args,
                                                   MArgument res) {
  (void)argc;
  char   *name    = MArgument_getUTF8String(args[0]);
  char   *source  = MArgument_getUTF8String(args[1]);
  MTensor gridT   = MArgument_getMTensor(args[2]);
  MTensor blockT  = MArgument_getMTensor(args[3]);
  MTensor tidsT   = MArgument_getMTensor(args[4]);
  MTensor outsT   = MArgument_getMTensor(args[5]);
  mint    shared  = MArgument_getInteger(args[6]);

  u32 grid[3]  = {1, 1, 1};
  u32 block[3] = {1, 1, 1};
  mint  ng = libData->MTensor_getFlattenedLength(gridT);
  mint  nb = libData->MTensor_getFlattenedLength(blockT);
  mint *gd = libData->MTensor_getIntegerData(gridT);
  mint *bd = libData->MTensor_getIntegerData(blockT);
  for (mint i = 0; i < ng && i < 3; i++) grid [i] = (u32)gd[i];
  for (mint i = 0; i < nb && i < 3; i++) block[i] = (u32)bd[i];

  mint  n_args_m = libData->MTensor_getFlattenedLength(tidsT);
  mint  n_outs_m = libData->MTensor_getFlattenedLength(outsT);
  mint *tids_m   = libData->MTensor_getIntegerData(tidsT);
  mint *outs_m   = libData->MTensor_getIntegerData(outsT);
  u32 kid = 0;
  if (n_args_m >= 1 && n_args_m <= 64 && n_outs_m >= 1
      && n_outs_m <= n_args_m) {
    u32 arg_tids [64];
    u32 out_slots[64];
    for (mint i = 0; i < n_args_m; i++) arg_tids [i] = (u32)tids_m[i];
    for (mint i = 0; i < n_outs_m; i++) out_slots[i] = (u32)outs_m[i];
    kid = kernel_emit_custom_program(name, source, grid, block,
                                     arg_tids, (u32)n_args_m,
                                     out_slots, (u32)n_outs_m,
                                     (u32)shared);
  }
  libData->UTF8String_disown(name);
  libData->UTF8String_disown(source);
  MArgument_setInteger(res, (mint)kid);
  return LIBRARY_NO_ERROR;
}

// Fire an injected custom kernel once (kernel_custom_fire): dispatches
// on the arguments' backend and records into an active TJit capture.
// Returns 0 on success, -1 on failure.
EXTERN_C DLLEXPORT int thvm_wl_kernel_fire(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)libData; (void)argc;
  THVM_WL_RECOVER(kernel_fire);
  u32 kid = (u32)MArgument_getInteger(args[0]);
  int rc  = kernel_custom_fire(kid);
  THVM_WL_DONE();
  MArgument_setInteger(res, (mint)rc);
  return LIBRARY_NO_ERROR;
}

// Render a kernel as the C99 the CPU JIT compiles (cpu_jit_render_canon).
// Pass kid (KERNELS table index, 1..KERNELS_NEXT-1).  "" for a kernel the
// C renderer declines, which the interpreter runs.
EXTERN_C DLLEXPORT int thvm_wl_kernel_source_c(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)libData; (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  if (kid == 0 || kid >= KERNELS_NEXT) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  char *src = cpu_jit_render_canon(&KERNELS[kid]);
  if (src == NULL) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  MArgument_setUTF8String(res, src);
  return LIBRARY_NO_ERROR;
}

// Same but for the Metal renderer.  Routes through cg_emit_metal ->
// cg_emit_tile_metal -> cg_emit_via_uop, so the WL inspector sees exactly the MSL
// the dispatch ladder will hand to MTLLibrary.
EXTERN_C DLLEXPORT int thvm_wl_kernel_source_metal(WolframLibraryData libData,
                                                   mint argc, MArgument *args,
                                                   MArgument res) {
  (void)libData; (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  if (kid == 0 || kid >= KERNELS_NEXT) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  char *src = cg_emit_metal(&KERNELS[kid]);
  if (src == NULL) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  MArgument_setUTF8String(res, src);
  return LIBRARY_NO_ERROR;
}

// Per-kernel profile inspection.  All four return Integer; cap kid at
// KERNELS_NEXT to keep WL probes safe.
EXTERN_C DLLEXPORT int thvm_wl_kernel_flops(WolframLibraryData l, mint a,
                                            MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  u64 f = (kid > 0 && kid < KERNELS_NEXT) ? cg_kernel_flops(&KERNELS[kid]) : 0;
  MArgument_setInteger(res, (mint)f);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_bytes(WolframLibraryData l, mint a,
                                            MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  u64 ops = 0, mem = 0;
  if (kid > 0 && kid < KERNELS_NEXT) {
    cg_kernel_estimates(&KERNELS[kid], &ops, &mem);
  }
  MArgument_setInteger(res, (mint)mem);
  return LIBRARY_NO_ERROR;
}

// The index simplifier's certificate (src/uop/cert.c): begin records every
// rewrite until end, which writes the steps to the file at args[0] and gives
// their number, -1 when the file does not open.
EXTERN_C DLLEXPORT int thvm_wl_uop_cert_begin(WolframLibraryData l, mint a,
                                              MArgument *args, MArgument res) {
  (void)l;(void)a;(void)args;
  uop_cert_begin();
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_cert_end(WolframLibraryData l, mint a,
                                            MArgument *args, MArgument res) {
  (void)a;
  char *path = MArgument_getUTF8String(args[0]);
  uop_cert_end();
  FILE *f = fopen(path, "w");
  l->UTF8String_disown(path);
  if (f == NULL) {
    MArgument_setInteger(res, -1);
    return LIBRARY_NO_ERROR;
  }
  u32 nodes, untagged;
  u32 kept = uop_cert_write(f, &nodes, &untagged);
  fclose(f);
  MArgument_setInteger(res, (mint)kept);
  return LIBRARY_NO_ERROR;
}

// The roofline floor in microseconds, then the time each of the
// CG_FLOOR_TERMS bounds gives; all 0 where the floor declines.
EXTERN_C DLLEXPORT int thvm_wl_kernel_floor(WolframLibraryData l, mint a,
                                            MArgument *args, MArgument res) {
  (void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  mint n = 1 + CG_FLOOR_TERMS;
  MTensor out;
  l->MTensor_new(MType_Real, 1, &n, &out);
  double *dst = l->MTensor_getRealData(out);
  memset(dst, 0, (size_t)n * sizeof *dst);
  if (kid > 0 && kid < KERNELS_NEXT) {
    dst[0] = cg_kernel_floor_us(&KERNELS[kid], dst + 1);
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Expose KERNELS[kid].cached_lift.store_root as a raw Term integer that
// WL can wrap in TTerm and walk with TTermExpr/TTermSubexprs.  Use case:
// inspect the lifted DAG for residual UOP_BUFFERIZE / TAG_TEN leaves
// that the renderer would emit as `buf{loc}` undeclared identifiers
// before any GPU dispatch.  Returns 0 when the lift declined.
EXTERN_C DLLEXPORT int thvm_wl_kernel_store_root(WolframLibraryData l, mint a,
                                                 MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  Term r = (kid > 0 && kid < KERNELS_NEXT) ? KERNELS[kid].cached_lift.store_root : 0;
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// 0=none, 1=blas-dot, 2=blas-gemv, 3=blas-gemm, 4=jit, 5=interpreter,
// 6=metal-jit, 7=metal-op, 8=tile, 9=metal-tile, 10=metal-gemm,
// 11=metal-conv, 12=metal-gemv, 13=metal-alias.
EXTERN_C DLLEXPORT int thvm_wl_kernel_dispatch_kind(WolframLibraryData l, mint a,
                                                    MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)cg_kernel_dispatch_kind(kid));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_dispatch_count(WolframLibraryData l, mint a,
                                                     MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)cg_kernel_dispatch_count(kid));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_total_us(WolframLibraryData l, mint a,
                                               MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)cg_kernel_total_us(kid));
  return LIBRARY_NO_ERROR;
}

// The dylib the JIT loaded kid's program from; "" when it has not compiled it.
EXTERN_C DLLEXPORT int thvm_wl_kernel_jit_dylib_path(WolframLibraryData l, mint a,
                                                     MArgument *args, MArgument res) {
  (void)l;(void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  static char path[256];
  path[0] = '\0';
  if (kid != 0 && kid < KERNELS_NEXT) {
    cpu_jit_kernel_dylib_path(&KERNELS[kid], path, sizeof path);
  }
  MArgument_setUTF8String(res, path);
  return LIBRARY_NO_ERROR;
}

// === KpSchedule / TOpt surface (Phase 16 codegen variant scaffold) ===
//
// Snapshot of a kernel's axis-typed scheduling plan + applied opts.
// Packed as a flat {Integer, 1} for the WL side to decode:
//
//   [0]  n_axes
//   [1]  n_applied
//   [2 .. 2 + n_axes - 1]                  axis_types[i]
//   [2 + n_axes .. 2 + 2*n_axes - 1]       full_shape[i]
//   [2 + 2*n_axes ..]                      applied_opts as (op, axis, arg) triples
//
// The WL TKernelOpts wrapper turns this into the
// <|"AxisTypes", "FullShape", "Applied"|> association.
EXTERN_C DLLEXPORT int thvm_wl_kernel_axes_get(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  if (kid == 0 || kid >= KERNELS_NEXT) {
    mint dims[1] = {0};
    MTensor empty;
    libData->MTensor_new(MType_Integer, 1, dims, &empty);
    MArgument_setMTensor(res, empty);
    return LIBRARY_NO_ERROR;
  }
  KernelEntry const *ke = &KERNELS[kid];
  KpSchedule const *ax = ke->schedule;
  if (ax == NULL) {
    mint dims[1] = {0};
    MTensor empty;
    libData->MTensor_new(MType_Integer, 1, dims, &empty);
    MArgument_setMTensor(res, empty);
    return LIBRARY_NO_ERROR;
  }
  // Per-axis (kax_type, extent) from the lifted DAG; applied_opts from
  // KpSchedule.
  u8  kax[MAX_AXES];
  u32 ext[MAX_AXES];
  u32 n_axes = axes_collect(ke, kax, ext, MAX_AXES);
  u32 n_applied = (u32)ax->n_applied;
  mint total = (mint)(2 + 2 * n_axes + 3 * n_applied);
  mint dims[1] = {total};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  dst[0] = (mint)n_axes;
  dst[1] = (mint)n_applied;
  for (u32 i = 0; i < n_axes; i++) {
    dst[2 + i]          = (mint)kax[i];
    dst[2 + n_axes + i] = (mint)ext[i];
  }
  mint base = 2 + 2 * n_axes;
  for (u32 i = 0; i < n_applied; i++) {
    dst[base + 3 * i + 0] = (mint)ax->applied_opts[i].op;
    dst[base + 3 * i + 1] = (mint)ax->applied_opts[i].axis;
    dst[base + 3 * i + 2] = (mint)ax->applied_opts[i].arg;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Apply one TOpt to a kernel.  Returns 1 on success, 0 on validation
// failure (axis out of range, arg doesn't divide axis size, opts
// table full).  Op encoding matches KOP_* in src/thvm.h; the WL
// surface translates the TOpt op_String into the integer.
EXTERN_C DLLEXPORT int thvm_wl_kernel_apply_opt(WolframLibraryData l, mint a,
                                                MArgument *args, MArgument res) {
  (void)l; (void)a;
  u32 kid  = (u32)MArgument_getInteger(args[0]);
  u32 op   = (u32)MArgument_getInteger(args[1]);
  u32 axis = (u32)MArgument_getInteger(args[2]);
  u32 arg  = (u32)MArgument_getInteger(args[3]);
  if (kid == 0 || kid >= KERNELS_NEXT) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  if (KERNELS[kid].schedule == NULL) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  KOpt opt = { (u8)op, axis, arg };
  MArgument_setInteger(res, (mint)kernel_apply_opt(&KERNELS[kid], opt));
  return LIBRARY_NO_ERROR;
}

// Autotune: bench-and-pick the winning TOpt for kid.  Returns 1 on
// "winning opt applied", 0 on "no opt beat baseline / no candidates
// / invalid kid".
EXTERN_C DLLEXPORT int thvm_wl_kernel_autotune(WolframLibraryData l, mint a,
                                               MArgument *args, MArgument res) {
  (void)l; (void)a;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  int won = kernel_autotune(kid);
  MArgument_setInteger(res, (mint)won);
  return LIBRARY_NO_ERROR;
}

// Bench every proposer candidate + the no-opt baseline.  Returns a
// flat {Integer, 1} of (op, axis, arg, us) quads - slot 0 is
// baseline.  Restores axes to baseline at exit so WL TKernelVariants
// can surface raw measurements without committing any opt.
EXTERN_C DLLEXPORT int thvm_wl_kernel_bench_variants(WolframLibraryData libData,
                                                     mint argc, MArgument *args,
                                                     MArgument res) {
  (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  KOpt opts[256];
  u64  uss [256];
  u32 n = 0;
  if (kid > 0 && kid < KERNELS_NEXT) {
    n = kernel_bench_variants(kid, opts, uss, (u32)(sizeof(opts)/sizeof(*opts)));
  }
  mint dims[1] = {(mint)(4 * n)};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < n; i++) {
    dst[4*i + 0] = (mint)opts[i].op;
    dst[4*i + 1] = (mint)opts[i].axis;
    dst[4*i + 2] = (mint)opts[i].arg;
    dst[4*i + 3] = (mint)uss [i];
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Shape-heuristic proposer.  Returns a flat {Integer, 1} of (op,
// axis, arg) triples; the WL surface decodes into a list of TOpt.
// Empty result for kid 0 / out-of-range / kernels with no
// proposable opts.
EXTERN_C DLLEXPORT int thvm_wl_kernel_propose(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  KOpt buf[256];
  u32  n = 0;
  if (kid > 0 && kid < KERNELS_NEXT) {
    n = kernel_opts_propose(&KERNELS[kid], buf, (u32)(sizeof(buf)/sizeof(*buf)));
  }
  mint dims[1] = {(mint)(3 * n)};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < n; i++) {
    dst[3*i + 0] = (mint)buf[i].op;
    dst[3*i + 1] = (mint)buf[i].axis;
    dst[3*i + 2] = (mint)buf[i].arg;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_program_cache_size(WolframLibraryData libData,
                                                          mint argc,
                                                          MArgument *args,
                                                          MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_program_key(WolframLibraryData libData,
                                                  mint argc,
                                                  MArgument *args,
                                                  MArgument res) {
  (void)libData; (void)argc;
  u32 kid = (u32)MArgument_getInteger(args[0]);
  if (kid == 0 || kid >= KERNELS_NEXT) {
    MArgument_setInteger(res, 0);
    return LIBRARY_NO_ERROR;
  }
  u64 key = kautotune_structural_key(&KERNELS[kid]);
  // mint is 64-bit on darwin-arm64; cast straight through.
  MArgument_setInteger(res, (mint)key);
  return LIBRARY_NO_ERROR;
}

// Register a shape annotation for a TLam-bound variable.  args[0]
// is the LAM's heap loc; args[1] is a rank-1 Int array of
// dimension extents (length = ndim).  TVAR(loc) lookups via
// term_shape_in then return this shape - letting materialize
// compile bodies whose bound vars are still pre-substitution.
EXTERN_C DLLEXPORT int thvm_wl_lam_shape_set(WolframLibraryData libData,
                                              mint argc,
                                              MArgument *args,
                                              MArgument res) {
  (void)argc;
  u64 lam_loc = (u64)MArgument_getInteger(args[0]);
  MTensor dims = MArgument_getMTensor(args[1]);
  mint *src   = libData->MTensor_getIntegerData(dims);
  mint nrank  = libData->MTensor_getFlattenedLength(dims);
  Shape s = {0};
  s.ndim = (u32)(nrank > MAX_DIM ? MAX_DIM : nrank);
  for (u32 i = 0; i < s.ndim; i++) s.dims[i] = (u32)src[i];
  lam_shape_set(lam_loc, &s);
  MArgument_setInteger(res, 0);
  return LIBRARY_NO_ERROR;
}

// Number of currently-registered LAM shape annotations.  Tests
// use this to assert "the annotation survived a round-trip
// through TDef + TRef + alo_realize".
EXTERN_C DLLEXPORT int thvm_wl_lam_shape_count(WolframLibraryData libData,
                                                mint argc,
                                                MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)lam_shape_count());
  return LIBRARY_NO_ERROR;
}

// Run term_shape_in on an arbitrary Term and return the shape as
// a rank-1 Int array.  Empty array on failure (shape unknown).
EXTERN_C DLLEXPORT int thvm_wl_term_shape_in(WolframLibraryData libData,
                                              mint argc,
                                              MArgument *args,
                                              MArgument res) {
  (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  Shape s = {0};
  int ok = term_shape_in(t, 0, &s);
  mint dims[1] = {ok ? (mint)s.ndim : 0};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  if (ok) {
    mint *dst = libData->MTensor_getIntegerData(out);
    for (u32 i = 0; i < s.ndim; i++) dst[i] = (mint)s.dims[i];
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Run term_dtype_in on an arbitrary Term and return its dtype code as
// an Int.  term_dtype_in always succeeds (defaults to DT_FP32), so the
// caller gets a usable dtype for any shapeable term - including an
// unrealized UOP whose dtype the runtime infers without materializing.
EXTERN_C DLLEXPORT int thvm_wl_term_dtype_in(WolframLibraryData libData,
                                             mint argc,
                                             MArgument *args,
                                             MArgument res) {
  (void)libData; (void)argc;
  Term t = (Term)MArgument_getInteger(args[0]);
  u32 dt = DT_FP32;
  term_dtype_in(t, 0, &dt);
  MArgument_setInteger(res, (mint)dt);
  return LIBRARY_NO_ERROR;
}

// === memory introspection (used by lenet-mnist/memory-probe.wls) ===
EXTERN_C DLLEXPORT int thvm_wl_tens_count(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  // Count tensors actually allocated (slot 0 is reserved sentinel).
  MArgument_setInteger(res, (mint)(TENS_NEXT > 0 ? TENS_NEXT - 1 : 0));
  return LIBRARY_NO_ERROR;
}

// Free the source uploads behind the resident transposed weights
// (THVM_TC_TRANSPOSE weight-move cache; schedule/materialize.c
// weight_move_trim_sources).  Call after the warmup + JIT captures: the
// captured kernels read only the pinned transposed leaves, so the 2-D
// fp8/bf16 source uploads are dead residency (~11.5 GB on the Krea 12B).
// Returns the device bytes freed.
EXTERN_C DLLEXPORT int thvm_wl_wm_trim(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)weight_move_trim_sources());
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_total_buf_bytes(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  // Sum live CPU buffer bytes (refcount > 0).  Walks the CPU_BUFS
  // table directly; not backend-agnostic, but the CPU backend is
  // the only one we currently train on.
  u64 total = 0;
  for (u64 i = 1; i < CPU_BUFS_NEXT; i++) {
    if (CPU_BUFS[i].refcount > 0) total += CPU_BUFS[i].nbytes;
  }
  MArgument_setInteger(res, (mint)total);
  return LIBRARY_NO_ERROR;
}

// === TMemoryPlan snapshot tables (mp1 of the visualization arc) ===
// Each function returns a flat MTensor of mints sized to the
// current table.  The WL side (MemoryPlan.wl) reshapes them into
// Association lists.

EXTERN_C DLLEXPORT int thvm_wl_kernel_table(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)argc; (void)args;
  // Cols per kernel: [n_inputs, output_tid, _reserved0, _reserved1,
  //                   consumer_count, output_numel, output_dtype].
  // Slot 2 was `fired` (removed since kernels re-fire on every redex,
  // OP2-style); slot 3 was `spliced` (removed with the multi-output
  // splice infrastructure).  Both kept as 0 placeholders so the
  // existing 7-col schema and TMemoryPlan column indexing stay
  // stable.
  mint nRows = (mint)(KERNELS_NEXT > 0 ? KERNELS_NEXT - 1 : 0);
  mint nCols = 7;
  mint dims[1] = {nRows * nCols};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint k = 0; k < nRows; k++) {
    KernelEntry *ke = &KERNELS[k + 1];
    dst[k * nCols + 0] = (mint)ke->n_inputs;
    dst[k * nCols + 1] = (mint)ke->output_tid;
    dst[k * nCols + 2] = 0;        /* reserved (was `fired`) */
    dst[k * nCols + 3] = 0;        /* reserved (was `spliced`) */
    dst[k * nCols + 4] = (mint)ke->consumer_count;
    dst[k * nCols + 5] = (mint)ke->output_numel;
    dst[k * nCols + 6] = (mint)ke->output_dtype;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_inputs(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)argc;
  mint kid = MArgument_getInteger(args[0]);
  if (kid <= 0 || (u32)kid >= KERNELS_NEXT) {
    MArgument_setMTensor(res, NULL);
    return LIBRARY_FUNCTION_ERROR;
  }
  KernelEntry *ke = &KERNELS[kid];
  mint dims[1] = {(mint)ke->n_inputs};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < ke->n_inputs; i++) dst[i] = (mint)ke->input_tids[i];
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Walk the UOP DAG rooted at `root` (a Term integer) and return the
// distinct TAG_TEN-leaf tids encountered.  Generic UOP-DAG -> leaves
// utility; TGrad / TGradMany are the first callers.  Cap silently
// truncates past 256 distinct leaves (well above any current
// workload's per-realize live-tensor count).
#define UOP_LEAF_TIDS_CAP 256
EXTERN_C DLLEXPORT int thvm_wl_uop_leaf_tids(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)argc;
  Term root = (Term)MArgument_getInteger(args[0]);
  u32 buf[UOP_LEAF_TIDS_CAP];
  u32 n = 0;
  uop_leaf_tids(root, buf, UOP_LEAF_TIDS_CAP, &n);
  mint dims[1] = {(mint)n};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < n; i++) dst[i] = (mint)buf[i];
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_tens_table(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)argc; (void)args;
  // Cols per tid: [producer_kid, buf_id, dtype, view_numel,
  //                view_contiguous, refcount, backend_id].
  mint nRows = (mint)(TENS_NEXT > 0 ? TENS_NEXT - 1 : 0);
  mint nCols = 7;
  mint dims[1] = {nRows * nCols};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint t = 0; t < nRows; t++) {
    TenDesc *d = &TENS[t + 1];
    dst[t * nCols + 0] = (mint)d->producer_kid;
    dst[t * nCols + 1] = (mint)d->buf_id;
    dst[t * nCols + 2] = (mint)d->dtype;
    dst[t * nCols + 3] = (mint)d->view.numel;
    dst[t * nCols + 4] = (mint)d->view.contiguous;
    dst[t * nCols + 5] = (mint)d->refcount;
    dst[t * nCols + 6] = (mint)(d->backend ? d->backend->id : 0);
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_cpu_buf_table(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)argc; (void)args;
  // Cols per buf: [nbytes, refcount, preserved, owns_data].
  mint nRows = (mint)(CPU_BUFS_NEXT > 0 ? CPU_BUFS_NEXT - 1 : 0);
  mint nCols = 4;
  mint dims[1] = {nRows * nCols};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint b = 0; b < nRows; b++) {
    CpuBuf *cb = &CPU_BUFS[b + 1];
    dst[b * nCols + 0] = (mint)cb->nbytes;
    dst[b * nCols + 1] = (mint)cb->refcount;
    dst[b * nCols + 2] = (mint)cb->preserved;
    dst[b * nCols + 3] = (mint)cb->owns_data;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

#ifdef THVM_HAS_METAL
extern u32  thvm_metal_buf_count(void);
extern void thvm_metal_buf_get(u32 i, u64 *nbytes_out, u32 *refcount_out);
extern void thvm_metal_buf_get_ex(u32 i, u64 *nbytes_out, u32 *refcount_out,
                                  u32 *borrowed_out, u32 *jit_pinned_out,
                                  u32 *owns_data_out, u32 *preserved_out);
extern u64  thvm_metal_live_bytes(void);
extern u64  thvm_metal_retained_bytes(void);
extern u64  thvm_metal_deferred_bytes(void);
extern u32  thvm_metal_deferred_len(void);
extern u32  thvm_metal_freelist_len(void);
extern u64  thvm_metal_peak_live_bytes(void);
extern u64  thvm_metal_peak_retained_bytes(void);
extern u64  thvm_metal_peak_deferred_bytes(void);
extern void thvm_metal_gpu_time(u64 *out_total_us, u64 *out_flush_count);
#endif

EXTERN_C DLLEXPORT int thvm_wl_metal_buf_table(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)argc; (void)args;
  // Cols per buf: [nbytes, refcount].  Metal has no preserved
  // bookkeeping, so the schema is narrower than CPU.
  // When the dylib was built without Metal, return an empty 0x2
  // tensor so the WL side can treat the result uniformly.
  mint nRows = 0;
#ifdef THVM_HAS_METAL
  u32 c = thvm_metal_buf_count();
  if (c > 1) nRows = (mint)(c - 1);
#endif
  mint nCols = 2;
  mint dims[1] = {nRows * nCols};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
#ifdef THVM_HAS_METAL
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint b = 0; b < nRows; b++) {
    u64 nbytes = 0; u32 refcount = 0;
    thvm_metal_buf_get((u32)(b + 1), &nbytes, &refcount);
    dst[b * nCols + 0] = (mint)nbytes;
    dst[b * nCols + 1] = (mint)refcount;
  }
#endif
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// Richer per-buffer dump for memory diagnostics.  Cols:
// [nbytes, refcount, borrowed, jit_pinned, owns_data, preserved].
EXTERN_C DLLEXPORT int thvm_wl_metal_buf_table_ex(WolframLibraryData libData, mint argc,
                                                  MArgument *args, MArgument res) {
  (void)argc; (void)args;
  mint nRows = 0;
#ifdef THVM_HAS_METAL
  u32 c = thvm_metal_buf_count();
  if (c > 1) nRows = (mint)(c - 1);
#endif
  mint nCols = 6;
  mint dims[1] = {nRows * nCols};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
#ifdef THVM_HAS_METAL
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint b = 0; b < nRows; b++) {
    u64 nbytes = 0; u32 rc = 0, bor = 0, pin = 0, own = 0, pre = 0;
    thvm_metal_buf_get_ex((u32)(b + 1), &nbytes, &rc, &bor, &pin, &own, &pre);
    dst[b * nCols + 0] = (mint)nbytes;
    dst[b * nCols + 1] = (mint)rc;
    dst[b * nCols + 2] = (mint)bor;
    dst[b * nCols + 3] = (mint)pin;
    dst[b * nCols + 4] = (mint)own;
    dst[b * nCols + 5] = (mint)pre;
  }
#endif
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_metal_buf_summary(WolframLibraryData libData, mint argc,
                                                 MArgument *args, MArgument res) {
  (void)argc; (void)args;
  // [live_bytes, retained_bytes, deferred_bytes, deferred_len,
  //  freelist_len, peak_live_bytes, peak_retained_bytes,
  //  peak_deferred_bytes].  live_bytes counts refcounted
  // user-visible buffers; retained_bytes also includes recycle-list
  // buffers still holding MTLBuffer storage.
  mint dims[1] = {8};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (u32 i = 0; i < 8; i++) dst[i] = 0;
#ifdef THVM_HAS_METAL
  dst[0] = (mint)thvm_metal_live_bytes();
  dst[1] = (mint)thvm_metal_retained_bytes();
  dst[2] = (mint)thvm_metal_deferred_bytes();
  dst[3] = (mint)thvm_metal_deferred_len();
  dst[4] = (mint)thvm_metal_freelist_len();
  dst[5] = (mint)thvm_metal_peak_live_bytes();
  dst[6] = (mint)thvm_metal_peak_retained_bytes();
  dst[7] = (mint)thvm_metal_peak_deferred_bytes();
#endif
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// thvm_wl_metal_gpu_time() - {total_gpu_us, flush_count}.  total_gpu_us
// is the summed [cmd GPUEndTime]-[cmd GPUStartTime] microseconds across
// every command-buffer flush/submit since metal_init; flush_count is
// the number of flushes/submits (incl. empty).  Zero/zero on a non-
// Metal build.  WL side reads via TMetalGpuTime[].
EXTERN_C DLLEXPORT int thvm_wl_metal_gpu_time(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)argc; (void)args;
  mint dims[1] = {2};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  dst[0] = 0; dst[1] = 0;
#ifdef THVM_HAS_METAL
  u64 total_us = 0, flush_count = 0;
  thvm_metal_gpu_time(&total_us, &flush_count);
  dst[0] = (mint)total_us;
  dst[1] = (mint)flush_count;
#endif
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// thvm_wl_metal_perop_profile() - per-kernel true GPU-time breakdown.
// Returns a flat Integer MTensor of 6-tuples
//   [kid, gpu_us, gpu_samples, dispatch_count, flops, dispatch_kind]
// one row per live kernel that has at least one GPU-time sample (i.e.
// fired under THVM_METAL_PROFILE_PEROP=1 on the Metal backend).  Empty
// (0-row) tensor when no kernel has samples - including non-Metal
// builds and runs without THVM_METAL_PROFILE_PEROP=1.  WL side reads
// via TMetalPerOpProfile[].
EXTERN_C DLLEXPORT int thvm_wl_metal_perop_profile(WolframLibraryData libData, mint argc,
                                                   MArgument *args, MArgument res) {
  (void)argc; (void)args;
  enum { NCOLS = 6 };
  // First pass: count rows with samples.
  mint nRows = 0;
  for (u32 kid = 1; kid < KERNELS_NEXT; kid++) {
    if (cg_kernel_gpu_samples(kid) > 0) nRows++;
  }
  mint dims[1] = {nRows * NCOLS};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  mint r = 0;
  for (u32 kid = 1; kid < KERNELS_NEXT; kid++) {
    u64 samples = cg_kernel_gpu_samples(kid);
    if (samples == 0) continue;
    dst[r * NCOLS + 0] = (mint)kid;
    dst[r * NCOLS + 1] = (mint)cg_kernel_gpu_us(kid);
    dst[r * NCOLS + 2] = (mint)samples;
    dst[r * NCOLS + 3] = (mint)cg_kernel_dispatch_count(kid);
    dst[r * NCOLS + 4] = (mint)cg_kernel_flops(&KERNELS[kid]);
    dst[r * NCOLS + 5] = (mint)cg_kernel_dispatch_kind(kid);
    r++;
  }
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_kernel_info(WolframLibraryData libData, mint argc,
                                           MArgument *args, MArgument res) {
  (void)argc;
  mint kid = MArgument_getInteger(args[0]);
  if (kid < 0 || (u32)kid >= KERNELS_NEXT) {
    MArgument_setMTensor(res, NULL);
    return LIBRARY_FUNCTION_ERROR;
  }
  KernelEntry *ke = &KERNELS[kid];
  // Return a flat MTensor: [n_inputs, n_ops=0, output_numel, output_dtype].
  // n_ops stays in the header for backward compatibility with WL callers
  // that still read it; the per-op program[] array no longer exists.
  mint nFields = 4;
  mint dims[1] = {nFields};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  dst[0] = (mint)ke->n_inputs;
  dst[1] = 0;
  dst[2] = (mint)ke->output_numel;
  dst[3] = (mint)ke->output_dtype;
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

// === REF / ALO surface ===

EXTERN_C DLLEXPORT int thvm_wl_def_register(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32  name = (u32) MArgument_getInteger(args[0]);
  Term body = (Term)MArgument_getInteger(args[1]);
  thvm_def_register(name, body);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_new_ref(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 name = (u32)MArgument_getInteger(args[0]);
  Term r = term_new_ref(name);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// === AOT (Bend2-style fork-emitting AOT, Phase 4 surface) ============
//
// Phase 1+2 built the runtime + emitter in src/aot/.  This is the
// minimum WL bridge so users can drive the emitter from
// WolframInstitute`THVMLink`AOT and inspect what gets generated.  TAOTCompile (the
// dlopen path) lands as the OPS-indirection ABI matures; for now
// TAOTEmit returns the source string and tests / docs can run it
// through the standalone-binary path proven by tests/test_aot_e2e.c.

EXTERN_C DLLEXPORT int thvm_wl_aot_emit_program(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)argc;
  u32 def_id      = (u32) MArgument_getInteger(args[0]);
  const char *nm  =       MArgument_getUTF8String(args[1]);

  char *src = thvm_aot_emit_program(def_id, nm);
  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)nm);
  }
  if (src == NULL) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  MArgument_setUTF8String(res, src);
  return LIBRARY_NO_ERROR;
}

// Phase 4 iter E3: compile + load+run bridges.

EXTERN_C DLLEXPORT int thvm_wl_aot_compile(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)argc;
  u32 def_id      = (u32) MArgument_getInteger(args[0]);
  const char *nm  =       MArgument_getUTF8String(args[1]);

  char *path = thvm_aot_compile_to_dylib(def_id, nm);
  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)nm);
  }
  if (path == NULL) {
    MArgument_setUTF8String(res, (char *)"");
    return LIBRARY_NO_ERROR;
  }
  // path is malloc'd by build.c - WL takes ownership via UTF8String
  // and frees via UTF8String_disown when done.  Hand it over.
  MArgument_setUTF8String(res, path);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_aot_run(WolframLibraryData libData,
                                       mint argc, MArgument *args,
                                       MArgument res) {
  (void)argc;
  const char *path = MArgument_getUTF8String(args[0]);
  const char *nm   = MArgument_getUTF8String(args[1]);
  u64 input        = (u64)MArgument_getInteger(args[2]);

  THVM_WL_RECOVER(aot_run);
  u64 result = thvm_aot_load_and_run(path, nm, input);
  THVM_WL_DONE();

  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)path);
    libData->UTF8String_disown((char *)nm);
  }
  MArgument_setInteger(res, (mint)result);
  return LIBRARY_NO_ERROR;
}

// 4-input variant for multi-arg defs (build, ack, gab_tak, ...).
// Extra slots default to 0; the dispatch ignores trailing args.
EXTERN_C DLLEXPORT int thvm_wl_aot_run4(WolframLibraryData libData,
                                        mint argc, MArgument *args,
                                        MArgument res) {
  (void)argc;
  const char *path = MArgument_getUTF8String(args[0]);
  const char *nm   = MArgument_getUTF8String(args[1]);
  u64 in0 = (u64)MArgument_getInteger(args[2]);
  u64 in1 = (u64)MArgument_getInteger(args[3]);
  u64 in2 = (u64)MArgument_getInteger(args[4]);
  u64 in3 = (u64)MArgument_getInteger(args[5]);

  THVM_WL_RECOVER(aot_run4);
  u64 result = thvm_aot_load_and_run4(path, nm, in0, in1, in2, in3);
  THVM_WL_DONE();

  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)path);
    libData->UTF8String_disown((char *)nm);
  }
  MArgument_setInteger(res, (mint)result);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_new_pri(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 prim_id = (u32)MArgument_getInteger(args[0]);
  Term r = term_new_pri(prim_id);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Phase 7 iter T: build a CTR cell in BOOK_HEAP (rather than the
// dynamic HEAP that term_new_ctr / TCtr use).  The Metal kernel's
// `device Term *heap` MTLBuffer is zero-copy bound to BOOK_HEAP, so
// CTRs destined as inputs to the Metal AOT path need to live there
// for the kernel's destructure path (heap[scrutinee_val + 1+i]) to
// dereference correctly.
//
// Args: [label (Integer), children (Integer rank-1 MTensor)].
// Returns: TAG_CTR Term whose val points into BOOK_HEAP.
EXTERN_C DLLEXPORT int thvm_wl_term_new_book_ctr(WolframLibraryData libData,
                                                  mint argc, MArgument *args,
                                                  MArgument res) {
  (void)argc;
  mint label = MArgument_getInteger(args[0]);
  MTensor t  = MArgument_getMTensor(args[1]);
  mint n     = libData->MTensor_getFlattenedLength(t);
  const mint *data = libData->MTensor_getIntegerData(t);
  if (n < 0 || n > 64) return LIBRARY_FUNCTION_ERROR;

  u64 loc = book_alloc((u64)(1 + n));
  // n_cell: NUM(n) with DT_INT32 ext, mirroring term_new_ctr.
  book_set(loc, term_new(0, TAG_NUM, DT_INT32, (u64)n));
  for (mint i = 0; i < n; i++) {
    book_set(loc + 1 + (u64)i, (Term)data[i]);
  }
  Term out = term_new(0, TAG_CTR, (u32)label, loc);
  MArgument_setInteger(res, (mint)out);
  return LIBRARY_NO_ERROR;
}

// Phase 7 iter J + Q: parallel-pool variant.  Args:
//   [path, name, n_threads, arg0, arg1, arg2, arg3]
// Dispatches the AOT'd def through aot_run_parallel with n_threads
// workers.  Each worker's own CURRENT_WNF_STATE (aot_worker_main) makes
// bodies that re-enter wnf safe.
EXTERN_C DLLEXPORT int thvm_wl_aot_run4_pooled(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)argc;
  const char *path = MArgument_getUTF8String(args[0]);
  const char *nm   = MArgument_getUTF8String(args[1]);
  u32 n_threads = (u32)MArgument_getInteger(args[2]);
  u64 in0 = (u64)MArgument_getInteger(args[3]);
  u64 in1 = (u64)MArgument_getInteger(args[4]);
  u64 in2 = (u64)MArgument_getInteger(args[5]);
  u64 in3 = (u64)MArgument_getInteger(args[6]);

  u64 result = thvm_aot_load_and_run4_pooled(path, nm, n_threads,
                                              in0, in1, in2, in3);

  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)path);
    libData->UTF8String_disown((char *)nm);
  }
  MArgument_setInteger(res, (mint)result);
  return LIBRARY_NO_ERROR;
}

// Phase 7 iter E: AOT-on-Metal end-to-end via WL.
// Args: [def_id, name, arg0, arg1, arg2, arg3].  Unused arg slots
// (beyond the def's TLam-peel arity) are ignored by the emitted
// kernel.  Returns the resulting Term as an Integer.
//
// Forward decl mirrors the prototype in src/backend/metal/_.m.
extern Term thvm_aot_metal_compile_and_run(
    const char *name, u32 def_id,
    Term *args, u32 n_args,
    Term *book_heap, u64 book_cells,
    u64 *book_next_inout);

// Phase 7 iter QQ: WL surface for the OP2 batch dispatcher.  Args:
//   [root_locs_mtensor (Integer rank-1 of book_heap locs of OP2 cells)]
// Returns: Integer rank-1 MTensor of N result Terms.
extern int thvm_aot_metal_op2_fold_batch(Term *book_heap, u64 book_cells,
                                          u64 *root_locs, u32 n_roots,
                                          Term *result_out);

EXTERN_C DLLEXPORT int thvm_wl_aot_metal_op2_fold_batch(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  MTensor in_t = MArgument_getMTensor(args[0]);
  mint n = libData->MTensor_getFlattenedLength(in_t);
  if (n < 0 || n > 65536) return LIBRARY_FUNCTION_ERROR;
  const mint *in_data = libData->MTensor_getIntegerData(in_t);

  // Marshal root_locs (mint -> u64) and allocate result buffer.
  u64 *root_locs = (u64 *)malloc((size_t)n * sizeof(u64));
  Term *results  = (Term *)malloc((size_t)n * sizeof(Term));
  if (root_locs == NULL || results == NULL) {
    free(root_locs); free(results);
    return LIBRARY_FUNCTION_ERROR;
  }
  for (mint i = 0; i < n; i++) root_locs[i] = (u64)in_data[i];

  int rc = thvm_aot_metal_op2_fold_batch(
      BOOK_HEAP, BOOK_CAP, root_locs, (u32)n, results);
  if (rc != 0) {
    free(root_locs); free(results);
    return LIBRARY_FUNCTION_ERROR;
  }

  // Pack results into an output MTensor.
  MTensor out_t;
  mint dims[1] = { n };
  if (libData->MTensor_new(MType_Integer, 1, dims, &out_t) != 0) {
    free(root_locs); free(results);
    return LIBRARY_FUNCTION_ERROR;
  }
  mint *out_data = libData->MTensor_getIntegerData(out_t);
  for (mint i = 0; i < n; i++) out_data[i] = (mint)results[i];

  free(root_locs); free(results);
  MArgument_setMTensor(res, out_t);
  return LIBRARY_NO_ERROR;
}

// Phase 7 iter Y: variable-arity Metal AOT run.  Args:
//   [def_id, name, args_mtensor (Integer rank-1)]
// args_mtensor carries the Term values packed as int64s.  No upper
// bound on length beyond what AotMaxBufferLength allows the kernel
// to bind.  Replaces thvm_wl_aot_metal_run4 once the WL side
// switches over.
EXTERN_C DLLEXPORT int thvm_wl_aot_metal_run_n(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  u32 def_id = (u32)MArgument_getInteger(args[0]);
  const char *name = MArgument_getUTF8String(args[1]);
  MTensor t = MArgument_getMTensor(args[2]);
  mint n    = libData->MTensor_getFlattenedLength(t);
  if (n < 0 || n > 64) {
    if (libData->UTF8String_disown != NULL) {
      libData->UTF8String_disown((char *)name);
    }
    return LIBRARY_FUNCTION_ERROR;
  }
  const mint *data = libData->MTensor_getIntegerData(t);
  Term targs[64];
  for (mint i = 0; i < n; i++) targs[i] = (Term)data[i];

  u64 book_next_state = BOOK_NEXT;
  Term result = thvm_aot_metal_compile_and_run(
      name, def_id, targs, (u32)n,
      BOOK_HEAP, BOOK_CAP, &book_next_state);
  BOOK_NEXT = book_next_state;
  if (libData != NULL && libData->UTF8String_disown != NULL) {
    libData->UTF8String_disown((char *)name);
  }
  MArgument_setInteger(res, (mint)result);
  return LIBRARY_NO_ERROR;
}

// === Iter Z+2 step 4: generic per-def runner =============================
//
// Dispatches the static aot_ic_def_run PSO with the def's book root
// Term as a constant.  No per-def MSL emit / xcrun roundtrip.
//
// Args (mint Integer):
//   args[0] : def_id (looks up DEFS[def_id] for the book root)
//   args[1] : MTensor of args (Integer, 1d) - caller args as Term raws
// Returns: Integer Term (the WHNF result, dyn-migrated unless KEEP_BOOK).

extern Term thvm_aot_metal_ic_def_run(Term root, Term *args, u32 n_args,
    Term *book_heap, u64 book_cells, u64 *book_next_inout);

EXTERN_C DLLEXPORT int thvm_wl_aot_metal_ic_def_run(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  u32 def_id = (u32)MArgument_getInteger(args[0]);
  if (def_id >= DEFS_CAP || DEFS[def_id] == 0) return LIBRARY_FUNCTION_ERROR;
  Term root = DEFS[def_id];
  MTensor t = MArgument_getMTensor(args[1]);
  mint n = libData->MTensor_getFlattenedLength(t);
  if (n < 0 || n > 64) return LIBRARY_FUNCTION_ERROR;
  const mint *data = libData->MTensor_getIntegerData(t);
  Term targs[64];
  for (mint i = 0; i < n; i++) targs[i] = (Term)data[i];

  u64 book_next_state = BOOK_NEXT;
  Term result = thvm_aot_metal_ic_def_run(
      root, targs, (u32)n, BOOK_HEAP, BOOK_CAP, &book_next_state);
  BOOK_NEXT = book_next_state;
  MArgument_setInteger(res, (mint)result);
  return LIBRARY_NO_ERROR;
}

// === Iter Z+1: parallel cnf+collapse via aot_ic_collapse.metal ==========
//
// Walks the SUP-tree-rooted Term left in BOOK_HEAP by an iter-Z
// kernel, dispatches the static aot_ic_collapse PSO with grid =
// 2^depth, returns the per-leaf-path Term vector to WL.
//
// Args (mint Integer):
//   args[0] : root Term (the iter-Z output, BOOK_HEAP-rooted)
//   args[1] : depth (uint, must be <= 30)
// Returns: MTensor of mint Term values, length 2^depth.

extern u64 thvm_aot_metal_ic_collapse(
    Term root, u32 depth,
    Term *book_heap, u64 book_cells,
    u64 *book_next_inout,
    Term *out, u64 out_cap);

EXTERN_C DLLEXPORT int thvm_wl_aot_ic_collapse(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  Term root = (Term)MArgument_getInteger(args[0]);
  u32  depth = (u32)MArgument_getInteger(args[1]);
  if (depth > 30) return LIBRARY_FUNCTION_ERROR;
  u64 n = 1ULL << depth;
  Term *out = (Term *)malloc(n * sizeof(Term));
  if (out == NULL) return LIBRARY_FUNCTION_ERROR;
  u64 book_next_state = BOOK_NEXT;
  u64 nout = thvm_aot_metal_ic_collapse(
      root, depth, BOOK_HEAP, BOOK_CAP, &book_next_state,
      out, n);
  BOOK_NEXT = book_next_state;
  if (nout == 0) { free(out); return LIBRARY_FUNCTION_ERROR; }

  MTensor t;
  mint dims[1] = { (mint)nout };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &t);
  if (err != LIBRARY_NO_ERROR) { free(out); return err; }
  mint *dst = libData->MTensor_getIntegerData(t);
  for (u64 i = 0; i < nout; i++) dst[i] = (mint)out[i];
  free(out);
  MArgument_setMTensor(res, t);
  return LIBRARY_NO_ERROR;
}

// === Path B: Survey Propagation =========================================
//
// SP iteration loop on a CNF formula.  Caller passes the formula as
// CSR-flat literal arrays (signed 1-based ints; positive = +var,
// negative = -var) plus a clause-boundary array.  Returns the per-edge
// final eta vector after convergence or max_iters.
//
// Args:
//   args[0] : MTensor [Integer, 1] cnf_lits flat - all signed lits
//             concatenated across clauses
//   args[1] : MTensor [Integer, 1] cnf_bounds - bounds[c+1] is the
//             exclusive end index in cnf_lits of clause c (n_clauses+1
//             elements; bounds[0] always 0)
//   args[2] : Integer n_vars
//   args[3] : Integer max_iters
//   args[4] : Real damping (alpha in [0,1])
//   args[5] : Real threshold (convergence)
// Returns: MTensor [Real, 1] of length n_edges (final eta values).

extern int thvm_aot_metal_sp_run(
    const uint32_t *edges_clause, const uint32_t *edges_var,
    const uint8_t  *edges_sign,
    const uint32_t *clause_edges_off, const uint32_t *clause_edges_flat,
    const uint32_t *var_edges_off,    const uint32_t *var_edges_flat,
    uint32_t n_edges, uint32_t n_clauses, uint32_t n_vars,
    uint32_t max_iters, float damping, float threshold,
    float *out_eta);

EXTERN_C DLLEXPORT int thvm_wl_aot_sp_run(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  MTensor lits_t   = MArgument_getMTensor(args[0]);
  MTensor bounds_t = MArgument_getMTensor(args[1]);
  u32 n_vars       = (u32)MArgument_getInteger(args[2]);
  u32 max_iters    = (u32)MArgument_getInteger(args[3]);
  double damping_d = MArgument_getReal(args[4]);
  double thresh_d  = MArgument_getReal(args[5]);

  mint n_lits   = libData->MTensor_getFlattenedLength(lits_t);
  mint n_bounds = libData->MTensor_getFlattenedLength(bounds_t);
  if (n_bounds < 2 || n_lits < 0 || n_vars == 0) return LIBRARY_FUNCTION_ERROR;
  u32 n_edges   = (u32)n_lits;
  u32 n_clauses = (u32)(n_bounds - 1);

  const mint *src_lits   = libData->MTensor_getIntegerData(lits_t);
  const mint *src_bounds = libData->MTensor_getIntegerData(bounds_t);

  // Build edge arrays + CSR adjacencies.
  uint32_t *edges_clause = (uint32_t *)malloc(n_edges * sizeof(uint32_t));
  uint32_t *edges_var    = (uint32_t *)malloc(n_edges * sizeof(uint32_t));
  uint8_t  *edges_sign   = (uint8_t  *)malloc(n_edges * sizeof(uint8_t));
  uint32_t *clause_off   = (uint32_t *)malloc((n_clauses + 1) * sizeof(uint32_t));
  uint32_t *clause_flat  = (uint32_t *)malloc(n_edges * sizeof(uint32_t));
  uint32_t *var_off      = (uint32_t *)malloc((n_vars + 1) * sizeof(uint32_t));
  uint32_t *var_flat     = (uint32_t *)malloc(n_edges * sizeof(uint32_t));
  float    *out_eta      = (float    *)malloc(n_edges * sizeof(float));
  if (!edges_clause || !edges_var || !edges_sign ||
      !clause_off || !clause_flat || !var_off || !var_flat || !out_eta) {
    free(edges_clause); free(edges_var); free(edges_sign);
    free(clause_off); free(clause_flat); free(var_off); free(var_flat);
    free(out_eta);
    return LIBRARY_FUNCTION_ERROR;
  }

  // Fill edges from lits/bounds.  Clause c's edges are at indices
  // [bounds[c], bounds[c+1]).  Each lit is a signed 1-based var idx.
  for (u32 c = 0; c < n_clauses; c++) {
    clause_off[c] = (uint32_t)src_bounds[c];
  }
  clause_off[n_clauses] = (uint32_t)src_bounds[n_clauses];
  // clause_flat is the identity mapping at this point: edge e is at
  // position e in clause_flat for the clause it belongs to.
  for (u32 e = 0; e < n_edges; e++) clause_flat[e] = e;
  // Determine which clause each edge belongs to.
  u32 e = 0;
  for (u32 c = 0; c < n_clauses; c++) {
    u32 c_end = (uint32_t)src_bounds[c + 1];
    while (e < c_end) {
      mint lit = src_lits[e];
      u32 var_idx = (uint32_t)((lit > 0) ? (lit - 1) : (-lit - 1));
      edges_clause[e] = c;
      edges_var[e]    = var_idx;
      edges_sign[e]   = (lit > 0) ? 0u : 1u;  // 0=positive, 1=negative
      e++;
    }
  }
  // Build var->edges CSR.  Two-pass count + scatter.
  for (u32 v = 0; v <= n_vars; v++) var_off[v] = 0;
  for (u32 ee = 0; ee < n_edges; ee++) var_off[edges_var[ee] + 1]++;
  for (u32 v = 1; v <= n_vars; v++) var_off[v] += var_off[v - 1];
  uint32_t *var_cursor = (uint32_t *)malloc(n_vars * sizeof(uint32_t));
  for (u32 v = 0; v < n_vars; v++) var_cursor[v] = var_off[v];
  for (u32 ee = 0; ee < n_edges; ee++) {
    u32 v = edges_var[ee];
    var_flat[var_cursor[v]++] = ee;
  }
  free(var_cursor);

  int rc = thvm_aot_metal_sp_run(
      edges_clause, edges_var, edges_sign,
      clause_off, clause_flat, var_off, var_flat,
      n_edges, n_clauses, n_vars,
      max_iters, (float)damping_d, (float)thresh_d,
      out_eta);

  free(edges_clause); free(edges_var); free(edges_sign);
  free(clause_off); free(clause_flat); free(var_off); free(var_flat);
  if (rc < 0) { free(out_eta); return LIBRARY_FUNCTION_ERROR; }

  MTensor rt;
  mint dims[1] = { (mint)n_edges };
  int err = libData->MTensor_new(MType_Real, 1, dims, &rt);
  if (err != LIBRARY_NO_ERROR) { free(out_eta); return err; }
  double *dst = libData->MTensor_getRealData(rt);
  for (u32 ee = 0; ee < n_edges; ee++) dst[ee] = (double)out_eta[ee];
  free(out_eta);
  MArgument_setMTensor(res, rt);
  return LIBRARY_NO_ERROR;
}

// === Path B step 2: SP-DEC SAT solver ===================================
//
// Top-level Survey Propagation + decimation solver.  Returns a
// satisfying assignment if found, indicates UNSAT, or reports
// "gave up" if neither resolved within max-decimations.
//
// Args:
//   args[0] : MTensor [Integer, 1] cnf_lits flat (signed 1-based)
//   args[1] : MTensor [Integer, 1] cnf_bounds (n_clauses+1)
//   args[2] : Integer n_vars
//   args[3] : Integer sp_max_iters (per-decimation SP cap)
//   args[4] : Real damping
//   args[5] : Real threshold
// Returns: MTensor [Integer, 1] of length n_vars+1; first entry is
//   status code (0=SAT, -1=UNSAT, 1=GAVE_UP, -2=ERROR), then n_vars
//   entries of {-1,+1} (assignment); meaningful only if status=0.

extern int thvm_aot_metal_sp_solve(
    const int32_t *cnf_lits, const uint32_t *cnf_bounds,
    uint32_t n_clauses, uint32_t n_vars,
    uint32_t sp_max_iters, float damping, float threshold,
    int8_t *out_assignment);

EXTERN_C DLLEXPORT int thvm_wl_aot_sp_solve(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  MTensor lits_t   = MArgument_getMTensor(args[0]);
  MTensor bounds_t = MArgument_getMTensor(args[1]);
  u32 n_vars       = (u32)MArgument_getInteger(args[2]);
  u32 sp_max_iters = (u32)MArgument_getInteger(args[3]);
  double damping_d = MArgument_getReal(args[4]);
  double thresh_d  = MArgument_getReal(args[5]);

  mint n_lits   = libData->MTensor_getFlattenedLength(lits_t);
  mint n_bounds = libData->MTensor_getFlattenedLength(bounds_t);
  if (n_bounds < 2 || n_lits < 0 || n_vars == 0) return LIBRARY_FUNCTION_ERROR;
  u32 n_clauses = (u32)(n_bounds - 1);

  const mint *src_lits   = libData->MTensor_getIntegerData(lits_t);
  const mint *src_bounds = libData->MTensor_getIntegerData(bounds_t);

  int32_t  *cnf_lits    = (int32_t *)malloc(n_lits * sizeof(int32_t));
  uint32_t *cnf_bounds  = (uint32_t *)malloc(n_bounds * sizeof(uint32_t));
  int8_t   *assign      = (int8_t   *)malloc(n_vars * sizeof(int8_t));
  if (!cnf_lits || !cnf_bounds || !assign) {
    free(cnf_lits); free(cnf_bounds); free(assign);
    return LIBRARY_FUNCTION_ERROR;
  }
  for (mint i = 0; i < n_lits; i++)   cnf_lits[i]   = (int32_t)src_lits[i];
  for (mint i = 0; i < n_bounds; i++) cnf_bounds[i] = (uint32_t)src_bounds[i];

  int rc = thvm_aot_metal_sp_solve(
      cnf_lits, cnf_bounds, n_clauses, n_vars,
      sp_max_iters, (float)damping_d, (float)thresh_d, assign);

  free(cnf_lits); free(cnf_bounds);

  MTensor rt;
  mint dims[1] = { (mint)(n_vars + 1) };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &rt);
  if (err != LIBRARY_NO_ERROR) { free(assign); return err; }
  mint *dst = libData->MTensor_getIntegerData(rt);
  dst[0] = (mint)rc;
  for (u32 v = 0; v < n_vars; v++) dst[v + 1] = (mint)assign[v];
  free(assign);
  MArgument_setMTensor(res, rt);
  return LIBRARY_NO_ERROR;
}

// === Lever 3: bitmask CNF eval ===========================================
//
// Direct CNF evaluation kernel; bypasses IC reduction.
//
// Args:
//   args[0] : MTensor of pos_masks (Integer, 1D, length n_clauses)
//   args[1] : MTensor of neg_masks (Integer, 1D, length n_clauses)
//   args[2] : n_vars (must equal log2 of returned tensor length, <= 30)
// Returns: MTensor of length 2^n_vars (Integer 0/1 per assignment).

extern u64 thvm_aot_metal_cnf_bitmask(
    const uint32_t *clauses_pos, const uint32_t *clauses_neg,
    uint32_t n_clauses, uint32_t n_vars,
    uint32_t *out, u64 out_cap);

EXTERN_C DLLEXPORT int thvm_wl_aot_cnf_bitmask(
    WolframLibraryData libData, mint argc, MArgument *args, MArgument res) {
  (void)argc;
  MTensor pos_t = MArgument_getMTensor(args[0]);
  MTensor neg_t = MArgument_getMTensor(args[1]);
  u32 n_vars = (u32)MArgument_getInteger(args[2]);

  mint n_clauses_p = libData->MTensor_getFlattenedLength(pos_t);
  mint n_clauses_n = libData->MTensor_getFlattenedLength(neg_t);
  if (n_clauses_p != n_clauses_n || n_clauses_p < 0 || n_vars > 30) {
    return LIBRARY_FUNCTION_ERROR;
  }
  u32 n_clauses = (u32)n_clauses_p;
  u64 n_leaves = 1ULL << n_vars;

  const mint *src_pos = libData->MTensor_getIntegerData(pos_t);
  const mint *src_neg = libData->MTensor_getIntegerData(neg_t);

  uint32_t *pos = (uint32_t *)malloc(n_clauses * sizeof(uint32_t));
  uint32_t *neg = (uint32_t *)malloc(n_clauses * sizeof(uint32_t));
  uint32_t *out = (uint32_t *)malloc(n_leaves * sizeof(uint32_t));
  if (!pos || !neg || !out) { free(pos); free(neg); free(out); return LIBRARY_FUNCTION_ERROR; }
  for (u32 i = 0; i < n_clauses; i++) {
    pos[i] = (uint32_t)src_pos[i];
    neg[i] = (uint32_t)src_neg[i];
  }

  u64 nout = thvm_aot_metal_cnf_bitmask(pos, neg, n_clauses, n_vars,
                                         out, n_leaves);
  free(pos); free(neg);
  if (nout == 0) { free(out); return LIBRARY_FUNCTION_ERROR; }

  MTensor rt;
  mint dims[1] = { (mint)nout };
  int err = libData->MTensor_new(MType_Integer, 1, dims, &rt);
  if (err != LIBRARY_NO_ERROR) { free(out); return err; }
  mint *dst = libData->MTensor_getIntegerData(rt);
  for (u64 i = 0; i < nout; i++) dst[i] = (mint)out[i];
  free(out);
  MArgument_setMTensor(res, rt);
  return LIBRARY_NO_ERROR;
}

// === PRI-WL callback dispatch =============================================
// THVM_PRIM_PRI fires inside wnf, deep in C-side recursion.  Two paths:
//
//   (A) SYNCHRONOUS via callLibraryCallbackFunction.  Available for
//       slots whose callback is a CompiledFunction (the ONLY thing
//       ConnectLibraryCallbackFunction accepts).  Re-entry is safe
//       because compiled code runs in OUR thread, not the kernel
//       evaluator - no deadlock.  Restriction: CompiledFunction's
//       body must be numerical; Print/$var/patterns hit cfex and
//       silently fail INSIDE the re-entry.  WL surface checks the
//       Head and routes to this path only for CompiledFunctions.
//
//   (B) QUEUED FALLBACK.  For Function / Symbol / anything non-
//       compiled, prim_pri appends (slot, snapshotted-value) to a
//       fixed-cap queue; WL's TPriDrain[] dequeues + dispatches
//       between TWnf invocations.  Snapshotting (pri_snapshot_value)
//       ensures recursive-loop iterations each see THEIR value
//       rather than the buffer's last-written state.
//
// Why not WSTP for arbitrary-WL sync?  EvaluatePacket from inside a
// LibraryFunction call deadlocks: the kernel is blocked waiting on
// our return, can't process incoming packets.  Verified empirically.
#define THVM_PRI_QUEUE_CAP 65536
#define THVM_PRI_SLOT_CAP    256
typedef struct { u32 slot; Term value; } PriQueueEntry;
static PriQueueEntry PRI_QUEUE[THVM_PRI_QUEUE_CAP];
static u32           PRI_QUEUE_LEN = 0;
static mint          PRI_CB_ID[THVM_PRI_SLOT_CAP] = {0};   // 0 = unbound

// (C) FOREIGN CALLBACK pointers: CreateForeignCallback in WL produces
// a libffi closure - a regular C function pointer that, when called,
// transitions back into the WL kernel evaluator and runs the registered
// WL function.  Re-entry is safe (libffi handles the kernel state) and
// works for ARBITRARY WL functions (no Compile restriction).
//
// Signature: int64_t (*)(int64_t).  WL callbacks receive the wnf'd Term
// as a raw int64; their return value OVERRIDES the redex result if
// nonzero, else the redex falls through to `cont`.  Trace-only callbacks
// just return 0; rewriting callbacks return the new Term.
typedef int64_t (*pri_foreign_fn)(int64_t);
static pri_foreign_fn PRI_FOREIGN_CB[THVM_PRI_SLOT_CAP] = {NULL};

EXTERN_C DLLEXPORT void thvm_pri_bind_foreign(int slot, void *fnptr) {
  if (slot < 0 || slot >= THVM_PRI_SLOT_CAP) return;
  PRI_FOREIGN_CB[slot] = (pri_foreign_fn)fnptr;
}

EXTERN_C DLLEXPORT void thvm_pri_unbind_foreign(int slot) {
  if (slot < 0 || slot >= THVM_PRI_SLOT_CAP) return;
  PRI_FOREIGN_CB[slot] = NULL;
}

EXTERN_C DLLEXPORT int thvm_wl_pri_last_cb_id(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, LAST_PRI_CB_ID);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_bind_pri_slot(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint slot  = MArgument_getInteger(args[0]);
  mint cb_id = MArgument_getInteger(args[1]);
  if (slot < 0 || slot >= THVM_PRI_SLOT_CAP) {
    MArgument_setInteger(res, 0);
    return LIBRARY_FUNCTION_ERROR;
  }
  PRI_CB_ID[slot] = cb_id;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_unbind_pri_slot(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  mint slot = MArgument_getInteger(args[0]);
  if (slot < 0 || slot >= THVM_PRI_SLOT_CAP) {
    MArgument_setInteger(res, 0);
    return LIBRARY_FUNCTION_ERROR;
  }
  if (PRI_CB_ID[slot] != 0 && CACHED_LIB_DATA) {
    CACHED_LIB_DATA->releaseLibraryCallbackFunction(PRI_CB_ID[slot]);
    PRI_CB_ID[slot] = 0;
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

static Term pri_snapshot_value(Term v) {
  if (term_tag(v) != TAG_TEN) return v;
  u32 src_tid = (u32)term_val(v);
  if (src_tid == 0 || src_tid >= TENS_NEXT) return v;
  TenDesc *sd = &TENS[src_tid];
  if (sd->backend == NULL) return v;
  // Phase A: gate on the dtypes whose buf_read/buf_write paths exist.
  if (sd->dtype != DT_FP32 && sd->dtype != DT_INT32) return v;
  u32 dst_tid = tensor_alloc(sd->backend, sd->view.shape, sd->dtype);
  if (dst_tid == 0) return v;
  u64 nbytes = dtype_storage_bytes(sd->dtype, sd->view.numel);
  void *tmp = malloc((size_t)nbytes);
  if (!tmp) { tensor_release(dst_tid); return v; }
  sd->backend->buf_read (sd->buf_id, tmp, nbytes);
  TENS[dst_tid].backend->buf_write(TENS[dst_tid].buf_id, tmp, nbytes);
  free(tmp);
  return term_new(0, TAG_TEN, sd->dtype, dst_tid);
}

// Returning variant: invoke the slot's callback synchronously and
// return its result Term (0 = no override, anything else = override
// the redex result).  prim_pri uses this; a non-zero return becomes
// the new redex value, otherwise the redex falls through to `cont`.
//
// Only the foreign-callback path can RETURN a value (libffi marshalls
// the WL fn's Integer return back as int64).  CompiledFunction +
// queued paths are observe-only - they always yield 0 here.
Term thvm_pri_wl_invoke_returning(u32 slot, Term value) {
  if (slot < THVM_PRI_SLOT_CAP && PRI_FOREIGN_CB[slot] != NULL) {
    return (Term)PRI_FOREIGN_CB[slot]((int64_t)value);
  }
  if (slot < THVM_PRI_SLOT_CAP && PRI_CB_ID[slot] != 0 && CACHED_LIB_DATA) {
    MArgument cb_args[1];
    MArgument cb_res;
    mint v_int = (mint)value;
    cb_args[0].integer = &v_int;
    mint res_int = 0;
    cb_res.integer = &res_int;
    CACHED_LIB_DATA->callLibraryCallbackFunction(
        PRI_CB_ID[slot], 1, cb_args, cb_res);
    return 0;   // Compiled callbacks don't return Terms
  }
  if (PRI_QUEUE_LEN < THVM_PRI_QUEUE_CAP) {
    PRI_QUEUE[PRI_QUEUE_LEN].slot  = slot;
    PRI_QUEUE[PRI_QUEUE_LEN].value = pri_snapshot_value(value);
    PRI_QUEUE_LEN++;
  }
  return 0;
}

EXTERN_C DLLEXPORT int thvm_wl_pri_drain(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)argc; (void)args;
  mint n     = (mint)PRI_QUEUE_LEN;
  mint dims[1] = {n * 2};
  MTensor out;
  libData->MTensor_new(MType_Integer, 1, dims, &out);
  mint *dst = libData->MTensor_getIntegerData(out);
  for (mint i = 0; i < n; i++) {
    dst[i * 2 + 0] = (mint)PRI_QUEUE[i].slot;
    dst[i * 2 + 1] = (mint)PRI_QUEUE[i].value;
  }
  PRI_QUEUE_LEN = 0;
  MArgument_setMTensor(res, out);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_new_op2(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32  op = (u32) MArgument_getInteger(args[0]);
  Term x  = (Term)MArgument_getInteger(args[1]);
  Term y  = (Term)MArgument_getInteger(args[2]);
  Term r = term_new_op2(op, x, y);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_new_mat(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32  m = (u32) MArgument_getInteger(args[0]);
  Term h = (Term)MArgument_getInteger(args[1]);
  Term f = (Term)MArgument_getInteger(args[2]);
  Term r = term_new_mat(m, h, f);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// TAG_EQL constructor: structural equality, strict on both args.
// Reducer (src/wnf/_.c) handles NUM-NUM, ERA/ANY short-circuits, and
// EQL-SUP commutes (both sides).  EQL-CTR / EQL-LAM rules come with
// the upcoming HVM4-port.  See `term_new_eql` in src/term/new_eql.c.
EXTERN_C DLLEXPORT int thvm_wl_term_new_eql(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term a = (Term)MArgument_getInteger(args[0]);
  Term b = (Term)MArgument_getInteger(args[1]);
  Term r = term_new_eql(a, b);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Dynamic-label SUP / DUP constructors.  The label is a *Term* (the
// caller already packed it via TVarFor / TNum / etc) so DSU/DDU can
// be built around any computed label term.
EXTERN_C DLLEXPORT int thvm_wl_term_new_dsu(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term lab = (Term)MArgument_getInteger(args[0]);
  Term a   = (Term)MArgument_getInteger(args[1]);
  Term b   = (Term)MArgument_getInteger(args[2]);
  Term r   = term_new_dsu(lab, a, b);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_term_new_ddu(WolframLibraryData libData, mint argc,
                                            MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  Term lab = (Term)MArgument_getInteger(args[0]);
  Term v   = (Term)MArgument_getInteger(args[1]);
  Term bod = (Term)MArgument_getInteger(args[2]);
  Term r   = term_new_ddu(lab, v, bod);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

// Structural equality (no reduction): 1 if a and b decode to the
// same tree shape modulo VAR alpha-aliasing, 0 otherwise.  Use
// thvm_wl_term_eq for the reducing variant.
EXTERN_C DLLEXPORT int thvm_wl_term_eq_struct(WolframLibraryData libData,
                                              mint argc, MArgument *args,
                                              MArgument res) {
  (void)libData; (void)argc;
  Term a = (Term)MArgument_getInteger(args[0]);
  Term b = (Term)MArgument_getInteger(args[1]);
  MArgument_setInteger(res, (mint)term_eq_struct(a, b));
  return LIBRARY_NO_ERROR;
}

// Reducing equality: cnf both sides, then structural.  Returns 1 /
// 0.  The result is well-defined only when both terms cnf to a
// SUP-free / CNF shape; if cnf returns a SUP at the root, the
// caller should collapse explicitly first.
EXTERN_C DLLEXPORT int thvm_wl_term_eq(WolframLibraryData libData,
                                       mint argc, MArgument *args,
                                       MArgument res) {
  (void)libData; (void)argc;
  Term a = (Term)MArgument_getInteger(args[0]);
  Term b = (Term)MArgument_getInteger(args[1]);
  THVM_WL_RECOVER(term_eq);
  mint eq = (mint)term_eq_cnf(a, b);
  THVM_WL_DONE();
  MArgument_setInteger(res, eq);
  return LIBRARY_NO_ERROR;
}

// === book heap / defs / ALO state I/O ===
//
// Used by Heap.wl HeapSnapshot / HeapInitialize to bundle DEFS,
// BOOK_HEAP, and ALO_STATES into a portable snapshot so a heap can
// survive a fresh kernel (TFree + TInit).  thvm_wl_reset clears only
// the dynamic heap; cross-restart roundtrip needs explicit access to
// the book/defs/alo state tables.

EXTERN_C DLLEXPORT int thvm_wl_book_pos(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)BOOK_NEXT);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_book_read(WolframLibraryData libData, mint argc,
                                         MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64 loc = (u64)MArgument_getInteger(args[0]);
  if (loc >= BOOK_CAP) {
    return LIBRARY_DIMENSION_ERROR;
  }
  MArgument_setInteger(res, (mint)book_read(loc));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_book_alloc(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64 size = (u64)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)book_alloc(size));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_book_set(WolframLibraryData libData, mint argc,
                                        MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u64  loc = (u64) MArgument_getInteger(args[0]);
  Term t   = (Term)MArgument_getInteger(args[1]);
  book_set(loc, t);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_def_get(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  Term t = (slot < DEFS_CAP) ? DEFS[slot] : 0;
  MArgument_setInteger(res, (mint)t);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_def_set(WolframLibraryData libData, mint argc,
                                       MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32  slot = (u32) MArgument_getInteger(args[0]);
  Term t    = (Term)MArgument_getInteger(args[1]);
  if (slot < DEFS_CAP) DEFS[slot] = t;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_states_next(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)ALO_STATES_NEXT);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_state_parent(WolframLibraryData libData, mint argc,
                                                MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 id = (u32)MArgument_getInteger(args[0]);
  u32 v  = (id < ALO_STATE_CAP && ALO_STATES) ? ALO_STATES[id].parent : 0;
  MArgument_setInteger(res, (mint)v);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_state_old_loc(WolframLibraryData libData, mint argc,
                                                 MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 id = (u32)MArgument_getInteger(args[0]);
  u64 v  = (id < ALO_STATE_CAP && ALO_STATES) ? ALO_STATES[id].old_loc : 0;
  MArgument_setInteger(res, (mint)v);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_state_new_loc(WolframLibraryData libData, mint argc,
                                                 MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 id = (u32)MArgument_getInteger(args[0]);
  u64 v  = (id < ALO_STATE_CAP && ALO_STATES) ? ALO_STATES[id].new_loc : 0;
  MArgument_setInteger(res, (mint)v);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_state_set(WolframLibraryData libData, mint argc,
                                             MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 id      = (u32)MArgument_getInteger(args[0]);
  u32 parent  = (u32)MArgument_getInteger(args[1]);
  u64 old_loc = (u64)MArgument_getInteger(args[2]);
  u64 new_loc = (u64)MArgument_getInteger(args[3]);
  if (id < ALO_STATE_CAP && ALO_STATES) {
    ALO_STATES[id].parent  = parent;
    ALO_STATES[id].old_loc = old_loc;
    ALO_STATES[id].new_loc = new_loc;
  }
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_alo_states_set_next(WolframLibraryData libData, mint argc,
                                                   MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 n = (u32)MArgument_getInteger(args[0]);
  ALO_STATES_NEXT = n;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_book_reset(WolframLibraryData libData, mint argc,
                                          MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  if (BOOK_HEAP)  memset(BOOK_HEAP,  0, BOOK_CAP * sizeof(Term));
  if (ALO_STATES) memset(ALO_STATES, 0, ALO_STATE_CAP * sizeof(AloState));
  for (u32 i = 0; i < DEFS_CAP; i++) DEFS[i] = 0;
  BOOK_NEXT       = 1;
  ALO_STATES_NEXT = 1;
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// === multi-context API ===
//
// Used by WL Context.wl to allocate / select / inspect / destroy
// contexts.  All scalar-in / scalar-out (slot ids are u32).

EXTERN_C DLLEXPORT int thvm_wl_context_create(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  // arg 0 = device name as Integer code (0=cpu, 1=metal); WL bridge
  // passes through dtypeCode-style enums so the C side avoids any
  // string handling.  -1 = "default" (NULL).
  mint dev = MArgument_getInteger(args[0]);
  const char *name = NULL;
  if      (dev == THVM_DEV_CPU)   name = "cpu";
  else if (dev == THVM_DEV_METAL) name = "metal";
  u32 slot = thvm_context_create(name);
  MArgument_setInteger(res, (mint)slot);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_context_select(WolframLibraryData libData, mint argc,
                                              MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  u32 prev = thvm_context_select(slot);
  MArgument_setInteger(res, (mint)prev);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_context_current(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)thvm_context_current());
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_context_destroy(WolframLibraryData libData, mint argc,
                                               MArgument *args, MArgument res) {
  (void)libData; (void)argc;
  u32 slot = (u32)MArgument_getInteger(args[0]);
  thvm_context_destroy(slot);
  MArgument_setInteger(res, 1);
  return LIBRARY_NO_ERROR;
}

// === Worker pool: thread count + per-run stats introspection ======
//
// `TThreads[n]` -> thvm_wl_pool_set_threads sets the worker count nf
// uses on the next call; 0 reverts to env-var precedence.
// `TThreads[]`  -> thvm_wl_pool_get_threads returns the resolved count.
// `TPoolStats[]` then reads scalar fields out of the most recent
// captured snapshot.
//
// Stats fields are exposed by integer code so the WL side can iterate
// without depending on struct layout.  The codes are mirrored in
// Pool.wl ($TPoolStatField).

EXTERN_C DLLEXPORT int thvm_wl_pool_set_threads(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc;
  mint n = MArgument_getInteger(args[0]);
  if (n < 0) n = 0;
  nf_set_threads((u32)n);
  MArgument_setInteger(res, (mint)nf_get_threads());
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_pool_get_threads(WolframLibraryData libData,
                                                mint argc, MArgument *args,
                                                MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)nf_get_threads());
  return LIBRARY_NO_ERROR;
}

// Pool-level scalars (n_workers, drain_rounds, drain_wall_ns, total_fires)
// addressed by integer code.  Returns 0 for unknown codes.
EXTERN_C DLLEXPORT int thvm_wl_pool_stats_pool_field(WolframLibraryData libData,
                                                     mint argc, MArgument *args,
                                                     MArgument res) {
  (void)libData; (void)argc;
  mint code = MArgument_getInteger(args[0]);
  const WnfPoolStats *s = wnf_pool_last_stats();
  u64 v = 0;
  switch (code) {
    case 0: v = s->n_workers;     break;   // n_workers
    case 1: v = s->drain_rounds;  break;   // drain_rounds
    case 2: v = s->drain_wall_ns; break;   // drain_wall_ns
    case 3: v = s->total_fires;   break;   // total_fires
    default: v = 0;
  }
  MArgument_setInteger(res, (mint)v);
  return LIBRARY_NO_ERROR;
}

// Per-worker scalar by (worker_id, field_code).  Field codes:
//   0 fires, 1 steals, 2 steal_attempts, 3 pushes,
//   4 active_ns, 5 idle_ns, 6 wakeups, 7 itrs_delta.
// Returns 0 if the worker_id is out of range or the code is unknown.
EXTERN_C DLLEXPORT int thvm_wl_pool_stats_worker_field(WolframLibraryData libData,
                                                       mint argc, MArgument *args,
                                                       MArgument res) {
  (void)libData; (void)argc;
  mint wid  = MArgument_getInteger(args[0]);
  mint code = MArgument_getInteger(args[1]);
  const WnfPoolStats *s = wnf_pool_last_stats();
  u64 v = 0;
  if (wid >= 0 && wid < (mint)s->n_workers) {
    const WnfWorkerStats *w = &s->workers[wid];
    switch (code) {
      case 0: v = w->fires;          break;
      case 1: v = w->steals;         break;
      case 2: v = w->steal_attempts; break;
      case 3: v = w->pushes;         break;
      case 4: v = w->active_ns;      break;
      case 5: v = w->idle_ns;        break;
      case 6: v = w->wakeups;        break;
      case 7: v = w->itrs_delta;     break;
      default: v = 0;
    }
  }
  MArgument_setInteger(res, (mint)v);
  return LIBRARY_NO_ERROR;
}

// === Phase E DAG-mode KOpt apply ===
// Mirror of py_uop_dag_apply_kopt in py/csource/thvm_py.c.  Lets WL
// drive the C-side DAG rewriter so wl/THVMLink/Kernel/Rewrite.wl can
// cross-validate its symbolic rule output against C output (both
// snapshotted via TTermExpr).
//
// args = (root_term, op, axis, arg)
// returns: new root term (0 on bail / unsupported KOpt)
EXTERN_C DLLEXPORT int thvm_wl_uop_dag_apply_kopt(WolframLibraryData libData,
                                                  mint argc,
                                                  MArgument *args,
                                                  MArgument res) {
  (void)libData; (void)argc;
  Term root = (Term)MArgument_getInteger(args[0]);
  KOpt opt;
  opt.op   = (u8)MArgument_getInteger(args[1]);
  opt.axis = (u8)MArgument_getInteger(args[2]);
  opt.arg  = (u32)MArgument_getInteger(args[3]);
  Term out = uop_dag_apply_kopt(root, opt);
  MArgument_setInteger(res, (mint)out);
  return LIBRARY_NO_ERROR;
}

// === Phase E UOp constructors ===
// The Phase-E INDEX-layer + BUFFER/STORE/AFTER/OPT opcodes need
// extern wrappers exposed to WL so the rewrite.wlt cross-validation
// suite can build canonical DAGs (RANGE-based matmul, softmax-shape
// reduces, etc.) without going through Python.  Mirror the matching
// py_uop_* exports in py/csource/thvm_py.c.

EXTERN_C DLLEXPORT int thvm_wl_uop_range(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)libData; (void)argc;
  u32 axis_id   = (u32)MArgument_getInteger(args[0]);
  u32 axis_type = (u32)MArgument_getInteger(args[1]);
  u32 extent    = (u32)MArgument_getInteger(args[2]);
  MArgument_setInteger(res, (mint)uop_range(axis_id, axis_type, extent));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_buffer(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)argc;
  u32 scope    = (u32)MArgument_getInteger(args[0]);
  u32 dtype    = (u32)MArgument_getInteger(args[1]);
  MTensor dims = MArgument_getMTensor(args[2]);
  u32 instance = (u32)MArgument_getInteger(args[3]);
  mint  n      = libData->MTensor_getFlattenedLength(dims);
  mint *raw    = libData->MTensor_getIntegerData(dims);
  u32   buf[MAX_DIM];
  for (mint i = 0; i < n && i < (mint)MAX_DIM; i++) buf[i] = (u32)raw[i];
  Term r = (instance == 0)
    ? uop_buffer     (scope, dtype, (u32)n, buf)
    : uop_buffer_inst(scope, dtype, (u32)n, buf, instance);
  MArgument_setInteger(res, (mint)r);
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_index_e(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)libData; (void)argc;
  Term buf  = (Term)MArgument_getInteger(args[0]);
  Term addr = (Term)MArgument_getInteger(args[1]);
  MArgument_setInteger(res, (mint)uop_index_e(buf, addr));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_int_binary(WolframLibraryData libData,
                                               mint argc, MArgument *args,
                                               MArgument res) {
  (void)libData; (void)argc;
  u32  opcode = (u32)MArgument_getInteger(args[0]);
  Term a = (Term)MArgument_getInteger(args[1]);
  Term b = (Term)MArgument_getInteger(args[2]);
  MArgument_setInteger(res, (mint)uop_int_binary(opcode, a, b));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_iwhere(WolframLibraryData libData,
                                           mint argc, MArgument *args,
                                           MArgument res) {
  (void)libData; (void)argc;
  Term cond  = (Term)MArgument_getInteger(args[0]);
  Term then_ = (Term)MArgument_getInteger(args[1]);
  Term else_ = (Term)MArgument_getInteger(args[2]);
  MArgument_setInteger(res, (mint)uop_iwhere(cond, then_, else_));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_invalid(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)libData; (void)argc; (void)args;
  MArgument_setInteger(res, (mint)uop_invalid());
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_opt(WolframLibraryData libData,
                                        mint argc, MArgument *args,
                                        MArgument res) {
  (void)libData; (void)argc;
  Term target = (Term)MArgument_getInteger(args[0]);
  u32  kind   = (u32)MArgument_getInteger(args[1]);
  u32  factor = (u32)MArgument_getInteger(args[2]);
  MArgument_setInteger(res, (mint)uop_opt(target, kind, factor));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_store(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)libData; (void)argc;
  Term buf   = (Term)MArgument_getInteger(args[0]);
  Term addr  = (Term)MArgument_getInteger(args[1]);
  Term value = (Term)MArgument_getInteger(args[2]);
  MArgument_setInteger(res, (mint)uop_store(buf, addr, value));
  return LIBRARY_NO_ERROR;
}

EXTERN_C DLLEXPORT int thvm_wl_uop_after(WolframLibraryData libData,
                                          mint argc, MArgument *args,
                                          MArgument res) {
  (void)libData; (void)argc;
  Term node       = (Term)MArgument_getInteger(args[0]);
  Term after_node = (Term)MArgument_getInteger(args[1]);
  MArgument_setInteger(res, (mint)uop_after(node, after_node));
  return LIBRARY_NO_ERROR;
}

// Integer-NUM atom (for stride coefficients and similar where the
// classifiers expect UOP_CONST(DT_INT32, bits).  Mirror of
// py_term_iconst.
EXTERN_C DLLEXPORT int thvm_wl_term_iconst(WolframLibraryData libData,
                                            mint argc, MArgument *args,
                                            MArgument res) {
  (void)libData; (void)argc;
  i32 v = (i32)MArgument_getInteger(args[0]);
  MArgument_setInteger(res, (mint)uop_const(DT_INT32, (u32)v));
  return LIBRARY_NO_ERROR;
}

// === ATP LibraryLink entries live in thvmlink_atp.c.  Single-TU
//     build is preserved by including the file directly. ===
#include "thvmlink_atp.c"

#ifdef THVM_TPTP_EMBEDDED
#include "thvmlink_tptp.c"
#endif
