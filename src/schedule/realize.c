// schedule/realize.c - one-shot materialize + wnf + per-step
// buffer pool rollback (sub-item b of the per-step buffer pool
// arc).
//
// Call from WL via thvm_wl_realize.  Equivalent to
// `wnf(thvm_materialize(expr))` plus an enclosing pool boundary
// that frees every CPU buffer alloc'd during the materialize+wnf
// EXCEPT those reachable from the result tensor's producer
// chain.
//
// Result-chain walk: starts at the result TenDesc's buf_id and
// recurses via TENS[t].producer_kid -> KERNELS[k].input_tids
// to mark every buffer the result depends on as preserved.
// The pool then rolls back skipping preserved bufs.

// Forward decl: CTR-bundle entry point used by thvm_realize when a
// caller hands us a TAG_CTR of independent root Terms (e.g. all the
// per-param ASSIGNs of one Adam step).  Defined below.
fn Term thvm_realize_many(Term ctr_term);

// Why the last thvm_realize / thvm_realize_many returned 0 ("" when it
// did not fail).  A realize error must not exit(): the py interpreter or
// the WolframKernel hosting the runtime has to survive it.
static char REALIZE_ERROR[320];

// Deferred heap collection for a host that holds raw Terms (realize.c).
fn char const *thvm_realize_error(void) {
  return REALIZE_ERROR;
}

fn void realize_error_clear(void) {
  REALIZE_ERROR[0] = '\0';
  (void)kernel_failed_take();
}

// The device a realize had to run on and could not (materialize records it), or -1.
static i32 REALIZE_DEAD_DEVICE = -1;

fn void realize_needs_device(i32 dev) {
  if (REALIZE_DEAD_DEVICE < 0) {
    REALIZE_DEAD_DEVICE = dev;
  }
}

// Fails the realize, with the reason, when `dev` cannot compute.
static int realize_device_failed(i32 dev) {
  char const *why = backend_unavailable_reason(dev);
  if (why[0] == '\0') {
    return 0;
  }
  snprintf(REALIZE_ERROR, sizeof REALIZE_ERROR, "device %s cannot compute: %s", thvm_dev_label(dev), why);
  return 1;
}

static int realize_dead_device_failed(void) {
  i32 dev = REALIZE_DEAD_DEVICE;
  REALIZE_DEAD_DEVICE = -1;
  return dev >= 0 && realize_device_failed(dev);
}

// A realize that fired a GC-stripped kernel computed on stale bytes
// (kernel_fire_by_id): fail it, as a cycle fails it, rather than return
// the result.
static int realize_stale_fire_failed(void) {
  u32 kid = kernel_stale_fire_take();
  if (kid == 0) {
    return 0;
  }
  snprintf(REALIZE_ERROR, sizeof REALIZE_ERROR,
           "realize fired kernel kid=%u, which the kernel GC stripped", kid);
  return 1;
}

// Fails the realize or replay when one of its kernels did not run.
fn int realize_kernel_failed(void) {
  u32 kid = kernel_failed_take();
  if (kid == 0) {
    return 0;
  }
  Backend *b = TENS[KERNELS[kid].output_tid].backend;
  snprintf(REALIZE_ERROR, sizeof REALIZE_ERROR,
           "kernel kid=%u did not run on %s, so its output holds no result", kid,
           b != NULL ? thvm_dev_label(backend_device_code(b)) : "no device");
  return 1;
}

// Forward-only reclaim (default ON; THVM_FWD_RECLAIM=0 disables).  The
// per-realize watermark rollback only reclaims buffers allocated DURING the
// current realize; a buffer an EARLIER realize allocated, that was `preserved`
// (WL-reachable) during that realize then dropped, is stranded below every
// later watermark and never freed.  The Qwen3-4B encoder hits this hard:
// each of 27 layers uploads ~0.37GB of fresh weights inside its own realize,
// so the device-resident set grows monotonically to ~8GB even though a
// single forward needs only the running activation + a few captured states.
// mark_gc_preserve(res) has just marked every buffer reachable from the live
// root set (result + EXTERN_PINNED_TERMS = all WL-held TTerms + DEFS), so any
// live buffer still UN-preserved is genuinely unreachable; free them
// table-wide.  Skipped during JIT capture (recorded buffers are jit_pinned,
// already excluded, and the per-realize rollback suffices on hot training
// steps).  Mirror: tinygrad frees a Buffer when its last LazyBuffer refcount
// drops; thvm approximates that with a mark-sweep at the realize boundary
// that owns the WL root set.  Call site invariant: mark_gc_preserve(res) has
// run and thvm_metal_buf_clear_preserved has NOT yet.

#ifdef THVM_HAS_CUDA
// Opt-in CUDA realize-boundary sweep gate (THVM_CUDA_FWD_RECLAIM=1),
// shared by thvm_realize_fwd_reclaim's sweep call and the post-rollback
// table-wide preserve clear below (without the clear, a buffer preserved
// once stays preserved at every later sweep and the reclaim frees nothing).
static int cuda_fwd_reclaim_enabled(void) {
  static int on = -1;
  if (on < 0) {
    const char *ce = getenv("THVM_CUDA_FWD_RECLAIM");
    on = (ce != NULL && ce[0] == '1') ? 1 : 0;
  }
  return on;
}
#endif

fn void thvm_realize_fwd_reclaim(void) {
  if (jit_is_capturing()) return;
  // Default ON: this is the faithful realize-boundary GC (free a buffer when its
  // last WL refcount drops), correct since the heap-rooted preserve scan below
  // fixed the cross-realize free bug, free on the hot loop (the table-wide free
  // rides the GPU flush the realize already pays), and a no-op on CPU/CUDA (the
  // thvm_metal_buf_* calls stub to 0 off Metal).  THVM_FWD_RECLAIM=0 disables it
  // for A/B debugging.  Cached once on the first realize.
  static int fwd_reclaim = -1;
  if (fwd_reclaim < 0) {
    const char *e = getenv("THVM_FWD_RECLAIM");
    fwd_reclaim = (e != NULL && e[0] == '0') ? 0 : 1;
  }
  if (!fwd_reclaim) return;
  // Overlay the heap-rooted preserve walk (the call the comment at the
  // thvm_realize preserve block promised but never wired up).  mark_gc_preserve
  // roots only at THIS realize's result + DEFS + EXTERN_PINNED, so a buffer
  // owned by a TenDesc that is referenced ONLY through a persistent,
  // hash-consed TAG_TEN heap leaf (a cross-realize materialized intermediate a
  // LATER realize will re-walk via view_resolve_inner's TAG_TEN base case) is
  // unreachable from those roots.  Without this scan the table-wide free below
  // reclaims that still-live buffer; the next realize's view_resolve_inner then
  // shares its dead buf_id (tensor_view_of re-increfs the freed slot) and binds
  // a nil MTLBuffer at a kernel input; the FLUX Stage-3 VAE flat-image bug.
  // The scan walks the live heap and preserves every TAG_TEN-reachable buffer,
  // a strict superset of the producer chain (see heap_rooted_preserve.c).  Runs
  // only on the (off-by-default) fwd-reclaim path, after the GPU flush the free
  // already pays, so it adds no cost to the hot training/replay loop.
  mark_heap_rooted_preserve();
  thvm_metal_buf_free_unpreserved_all();
#ifdef THVM_HAS_CUDA
  // CUDA mirror: without it, buffers stranded below later watermarks
  // accumulate across realizes/calls until the device OOMs (the Krea 256px
  // CALL2 cuMemAlloc-failure storm on the H100).  Same mark pass, same
  // sweep contract (see cuda_buf_free_unpreserved_all).  OPT-IN
  // (THVM_CUDA_FWD_RECLAIM=1) until the CUDA mark coverage is hardened the
  // way Metal's was: enabling it by default corrupted the Euler-sampler
  // repro (cold diff 0.296; a live buffer the mark pass misses gets
  // freed), so the default path stays byte-identical.
  if (cuda_fwd_reclaim_enabled()) cuda_buf_free_unpreserved_all();
#endif
  // Drop the preserve bits the scan set table-wide.  thvm_realize's
  // thvm_metal_buf_clear_preserved(metal_wm) only clears [metal_wm, NEXT); a
  // cross-realize buffer below the watermark would otherwise carry a stale
  // preserved=1 into the next realize's rollback and never be reclaimed.
  thvm_metal_buf_clear_preserved(1);
  // NOTE: no cuda_buf_clear_preserved(1) here; unlike Metal, the CUDA pool
  // rollback runs AFTER this function in thvm_realize and still needs the
  // mark bits; a table-wide clear here wiped them and the rollback freed the
  // live result (Euler-sampler corruption).  The post-rollback
  // cuda_buf_clear_preserved(cuda_wm) handles the clearing; the opt-in CUDA
  // sweep (THVM_CUDA_FWD_RECLAIM) must solve the stale-below-watermark bit
  // problem as part of its hardening.
}

// Auto-trigger a Cheney collection at a realize boundary on EITHER heap-cell
// pressure (the historical trigger) OR device-byte pressure.  The dyn heap
// fills slowly (a few cells per realize), but the dead graph cells of a
// discarded prior-realize result still name its LARGE device buffer, and the
// heap-rooted preserve scan keeps every buffer a heap cell names; device
// bytes grow ~6-8GB/denoise-step long before the heap-cell trigger fires.  A
// Cheney collection re-roots through EXTERN_PINNED (the live WL wrappers) and
// drops nothing WL still holds, but it compacts the heap so the next realize's
// fwd_reclaim free-unpreserved pass can reclaim the buffers of wrappers WL has
// released (extern_pin_manager).  Trigger when metal live bytes have grown
// past a bound since the last GC (default 512MB; THVM_GC_DEVICE_MB overrides,
// 0 disables).  Off-Metal thvm_metal_live_bytes() returns 0 -> never fires.
// `*res_io` rides the GC root set and is re-fetched after the space swap.
//
// A host whose own objects hold raw heap Terms (the py frontend: every lazy
// Tensor keeps its UOp graph as an integer) defers the collection: the
// realize only notes it, and the host runs it with its live Terms as extra
// roots through thvm_gc_collect_deferred, which relocates them in place.
// Collected here, the host's lazy graphs would point into the dead space.
static int GC_DEFER   = 0;
static int GC_PENDING = 0;
static u64 GC_DEVICE_BASELINE = 0;
static u64 GC_CUDA_BASELINE   = 0;

// A host that pins every Term it holds across a realize (the WL bridge: each
// TTerm wrapper is a pin) asks for the live cells to be kept in the low
// semi-space, where the scheduler's scratch arrays, which span HEAP_NEXT, stay
// small (gc_collect_low).  A realize that finds them in the high one (a
// collection outside a realize left them there, the prover's for one) then
// collects.  That collection roots only the realized expression and the side
// tables, so a caller that holds other lazy graphs unpinned, as a C test does,
// must not ask.
static int GC_LOW_SPACE = 0;

fn void thvm_gc_low_space(int on) {
  GC_LOW_SPACE = on;
}

fn void thvm_gc_defer(int on) {
  GC_DEFER = on;
}

fn int thvm_gc_pending(void) {
  return GC_PENDING;
}

static void thvm_realize_gc_run(Term *roots, u32 n_roots) {
  GC_PENDING = 0;
  gc_collect_low(roots, n_roots);
  GC_DEVICE_BASELINE = thvm_metal_live_bytes();
#ifdef THVM_HAS_CUDA
  GC_CUDA_BASELINE = cuda_buf_live_bytes();
#endif
}

fn void thvm_gc_collect_deferred(Term *roots, u32 n_roots) {
  if (!gc_enabled()) {
    GC_PENDING = 0;
    return;
  }
  thvm_realize_gc_run(roots, n_roots);
}

fn void thvm_realize_maybe_gc(Term *res_io) {
  if (!gc_enabled()) return;
  static int gc_kb_env        = -1;
  static int gc_device_mb_env = -1;
  static int gc_cuda_floor_gb = -1;
  if (gc_kb_env == -1) {
    const char *e = getenv("THVM_GC_KB");
    gc_kb_env = (e != NULL) ? atoi(e) : 0;
  }
  if (gc_device_mb_env == -1) {
    const char *e = getenv("THVM_GC_DEVICE_MB");
    gc_device_mb_env = (e != NULL) ? atoi(e) : 512;
  }
  if (gc_cuda_floor_gb == -1) {
    const char *e = getenv("THVM_CUDA_GC_FLOOR_GB");
    gc_cuda_floor_gb = (e != NULL) ? atoi(e) : 0;   // 0 = CUDA device-pressure GC OFF
  }
  u64 trigger_words = (gc_kb_env > 0)
                        ? (u64)gc_kb_env * 128
                        : (gc_from_end() - gc_from_start()) / 2;
  int heap_pressure = HEAP_NEXT > gc_from_start() + trigger_words;
  int device_pressure = 0;
  if (gc_device_mb_env > 0) {
    u64 dev = thvm_metal_live_bytes();
    if (dev > GC_DEVICE_BASELINE + (u64)gc_device_mb_env * (1ull << 20))
      device_pressure = 1;
  }
  // CUDA device-pressure trigger (opt-in via THVM_CUDA_GC_FLOOR_GB).  Counting
  // CUDA bytes unconditionally made the Cheney fire ~48x during the Krea 24GB
  // weight upload and poisoned the context with an async ILLEGAL_ADDRESS; the
  // upload phase roots weights through EXTERN_PINNED only AFTER each TToDevice
  // returns, so a mid-upload collect drops an in-flight weight.  Gating on a
  // FLOOR (well above the ~22GB resident weight set) sidesteps that: the GC only
  // fires once the DENOISE loop's intermediate leak grows past the floor, by
  // which point every weight is rooted and the collect is safe.  Pairs with the
  // THVM_CUDA_FWD_RECLAIM sweep: Cheney compacts the WL-finalized wrappers'
  // dead heap cells so the next realize's heap-rooted mark stops preserving
  // their buffers, and the sweep then reclaims them (the Metal denoise-loop
  // flow, now reachable on CUDA).
#ifdef THVM_HAS_CUDA
  if (gc_cuda_floor_gb > 0) {
    u64 cdev = cuda_buf_live_bytes();
    u64 floor = (u64)gc_cuda_floor_gb * (1ull << 30);
    if (cdev > floor && cdev > GC_CUDA_BASELINE + (u64)gc_device_mb_env * (1ull << 20))
      device_pressure = 1;
  }
#endif
  // thvm_gc_low_space: collect back when the realize left the live cells in
  // the high semi-space.
  int high_space = GC_LOW_SPACE && gc_from_start() != 0;
  if (!heap_pressure && !device_pressure && !high_space) return;
  if (GC_DEFER) {
    GC_PENDING = 1;
    return;
  }
  Term roots[1] = { *res_io };
  thvm_realize_gc_run(roots, 1);
  *res_io = roots[0];
}

// Under thvm_gc_low_space, a realize that starts with the live cells in the
// high semi-space collects back before it schedules.
static Term thvm_realize_low_space(Term expr) {
  if (!GC_LOW_SPACE || !gc_enabled() || gc_from_start() == 0 || GC_DEFER) return expr;
  Term roots[1] = { expr };
  thvm_realize_gc_run(roots, 1);
  return roots[0];
}

// === Ceiling-abort cleanup (Q2: the THVM_MAX_LIVE_BYTES retry-leak) ===
// When the Metal ceiling backstop fires mid-realize it longjmps straight out to
// the LibraryLink entry's THVM_WL_RECOVER, BYPASSING the pool-rollback at the
// normal realize exit; so every buffer this failed realize allocated leaks,
// and live bytes grow monotonically across retries (28->45 GB over ~333 failed
// realizes, the 20-min wedge).  We stash the entry pool watermarks + an active
// flag in globals; thvm_realize_ceiling_cleanup() (called from the recovery
// branch) HARD-rolls the pools back to those watermarks, freeing the orphaned
// in-progress buffers so the next realize starts clean.  An over-budget run then
// fails in seconds instead of leaking for 20 minutes.
typedef struct {
  u32 cpu_wm;
  u32 metal_wm;
  u32 cuda_wm;
  u32 device;     // the session default device to restore
} RealizeMarks;

static RealizeMarks REALIZE_ABORT_MARKS;
static int          REALIZE_ABORT_ACTIVE      = 0;
static u32          REALIZE_ABORT_SCOPE_DEPTH = 0;
static u32          REALIZE_ABORT_FIRE_DEPTH  = 0;

// Public: invoked by the LibraryLink ceiling-recovery branch (and safe to call
// when no realize is in flight; it no-ops).  Frees everything this realize
// allocated since its entry watermark.
fn void thvm_realize_ceiling_cleanup(void) {
  if (!REALIZE_ABORT_ACTIVE) return;
  REALIZE_ABORT_ACTIVE = 0;
  // Mid-pass death diagnostics: the OOM'd emit never reaches the drain, so
  // dump the capture-recycle pool's adoption stats here (an env-gated no-op).
  jit_caprecycle_stats_dump();
  // The longjmp interrupted dispatch mid-flight; drain/flush so a freed buffer
  // is not still referenced by an in-flight GPU command, then hard-roll the
  // pools (no "preserve"; the realize FAILED, its buffers are orphaned).
  RealizeMarks m = REALIZE_ABORT_MARKS;
  cpu_buf_pool_rollback(m.cpu_wm);
  thvm_metal_buf_pool_rollback_with_preserve(m.metal_wm);
  thvm_metal_buf_clear_preserved(m.metal_wm);
#ifdef THVM_HAS_CUDA
  cuda_buf_pool_rollback_with_preserve(m.cuda_wm);
  cuda_buf_clear_preserved(m.cuda_wm);
#endif
  // Unwind the scopes the realize entered: a fire scope left open would keep
  // the next realize from opening a new fire generation and ASSIGN pass, so a
  // kernel the failed realize fired would read as fired over its rolled-back
  // buffer.
  while (materialized_loc_scope_depth() > REALIZE_ABORT_SCOPE_DEPTH) {
    materialized_loc_scope_leave();
  }
  materialized_loc_clear();
  uop_mov_cache_reset();
  KERNEL_FIRE_SCOPE_DEPTH = REALIZE_ABORT_FIRE_DEPTH;
  if (CURRENT_CTX != NULL) {
    CURRENT_CTX->default_device = m.device;
  }
}

// Shared entry of thvm_realize and thvm_realize_many: pool watermarks, a fire
// scope, a clean loc -> tid cache, and the abort rollback armed so a fatal
// that longjmps out (thvm_realize_ceiling_cleanup) frees what this realize
// allocated.
static RealizeMarks realize_begin(u32 device) {
  RealizeMarks m = {0};
  m.device = device;
  grad_memo_begin_realize();
  m.cpu_wm   = cpu_buf_pool_begin();
  m.metal_wm = thvm_metal_buf_pool_begin();
#ifdef THVM_HAS_CUDA
  m.cuda_wm  = cuda_buf_pool_begin();
#endif
  REALIZE_ABORT_FIRE_DEPTH = KERNEL_FIRE_SCOPE_DEPTH;
  kernel_fire_scope_begin();
  backend_dispatch_begin_all();
  // A prior realize's intermediate, whose buffer the rollback may have
  // recycled, must not alias this realize's input.  Tests that call
  // bufferize_classify / thvm_materialize directly never populate the cache
  // (gated by the scope counter).
  materialized_loc_clear();
  if (materialized_loc_scope_depth() == 0) {
    stage_done_reset();
  }
  REALIZE_ABORT_MARKS       = m;
  REALIZE_ABORT_SCOPE_DEPTH = materialized_loc_scope_depth();
  REALIZE_ABORT_ACTIVE      = 1;
  materialized_loc_scope_enter();
  return m;
}

// Shared exit of thvm_realize and thvm_realize_many: preserve what the
// result reaches, roll the pools back past everything else, collect, and
// restore the session device.  0 when the realize fired a GC-stripped kernel.
static Term realize_end(RealizeMarks m, Term res) {
  backend_dispatch_end_all();
  kernel_fire_scope_end();

  // Tracing-GC preserve: walk the live root set (the result, every child of
  // a bundle, WNF_LAST_STACK, DEFS, the WL-pinned Terms) once, with the buffer
  // of each STAGE the realize lowered, which the host's tensors read from now
  // on (thvm_stage_lowered).
  u32   n_kids  = (term_tag(res) == TAG_CTR) ? term_ctr_n(res) : 0;
  u32   n_extra = n_kids + STAGE_DONE_LEN;
  Term *kids    = (n_extra != 0) ? (Term *)malloc((size_t)n_extra * sizeof(Term)) : NULL;
  if (n_extra != 0 && kids == NULL) {
    thvm_fatal("realize: out of memory for a bundle's roots");
  }
  for (u32 i = 0; i < n_kids; i++) {
    kids[i] = term_ctr_at(res, i);
  }
  for (u32 i = 0; i < STAGE_DONE_LEN; i++) {
    kids[n_kids + i] = STAGE_DONE_TO[i];
  }
  (void)mark_gc_preserve_all_roots_plus(res, kids, n_extra);
  free(kids);
  // Capture-time mark-park: the fwd_reclaim analogue for the capture path
  // (which skips fwd_reclaim; recorded buffers are jit_pinned and exempt
  // from every free).  A captured intermediate is safe to PARK (recycle its
  // storage for a later captured output) only if it is genuinely DEAD; no
  // later realize in this capture will read it.  The root-set walk above marks
  // the result, WNF stack, DEFS and EXTERN_PINNED WL wrappers, but
  // that is NOT sufficient: a per-projection velocity net carries its block
  // residual as a LAZY UOP fragment (the Fold accumulator `x + a + m`), and
  // the realized lin-output buffers that fragment references live in the dyn
  // heap as TAG_TEN cells that NO root-set wrapper reaches (WL's lazy GC may
  // have dropped the intermediate accumulator's wrapper, or it was never
  // pinned).  Overlaying mark_heap_rooted_preserve; the exact scan
  // fwd_reclaim uses; preserves every buffer a pending heap fragment still
  // references, so only buffers with NO future eager read are left unpreserved
  // and parked.  Without this overlay the sweep parks a still-live residual
  // input; a later lin-output adoption then zero-fills + overwrites it, and
  // the capture pass itself computes garbage (maxdiff ~3e5 vs eager on a
  // 12-block synthetic).  The overlay is conservative (it also preserves any
  // not-yet-collected dead heap cell's buffer -> that buffer isn't parked,
  // costing some recycling) but that is a memory-vs-correctness trade, and the
  // maybe_gc at the realize boundary compacts the heap so dead cells don't
  // accumulate across the capture's realizes.  Requires the capture-gated
  // clear_preserved(1) below: the root-set walk + this overlay mark
  // below-watermark buffers too, and without a table-wide clear each realize's
  // marks accrete; a buffer preserved ONCE would stay "preserved" (stale) at
  // every later sweep and never park.
  // THVM_JIT_STATIC_PACK replaces this realize-end reachability sweep with
  // online refcount-death recycling from metal_buf_decref (a buffer is parked
  // the instant its last live TenDesc drops; definitive static death, no heap
  // walk).  So skip the mark_heap_rooted_preserve overlay + the sweep under the
  // gate; the decref hook has already parked every dead intermediate.
  if (jit_is_capturing() && !jit_static_pack_enabled()) {
    mark_heap_rooted_preserve();
    thvm_metal_buf_park_unpreserved_pinned();
  }
  jit_capture_mark_preserved();

  // Reached the normal exit: disarm the ceiling-abort cleanup (the rollback
  // below supersedes it).  A subsequent non-realize entry's ceiling longjmp
  // must not roll back into this finished realize's stale watermarks.
  REALIZE_ABORT_ACTIVE = 0;

  // Arena planner cross-step leak fix: drop the preserved bit on
  // every arena view CpuBuf (and its parent arena) so pool_rollback
  // reclaims the entire arena cohort.  By construction arena views
  // hold internal forward intermediates of THIS realize (the
  // last_use>0 + consumer_count==1 gate in
  // arena_boundary_is_plannable excludes sinks/roots), so dropping
  // them is safe: the SINK lives in a standalone (non-arena)
  // CpuBuf and keeps its preserve flag.  Without this clear, the
  // gc-mark walk over the SINK result reaches view-tids embedded in
  // KERNELS[].input_tids chains, marks the views preserved, and the
  // parent-arena link in tensor_mark_buf_preserved keeps the entire
  // 600MB arena alive across the rollback (the symptom: peak grows
  // ~1.4GB -> 2.1GB by step 4 of BS=16 MNIST).  Tinygrad mirror:
  // tinygrad/schedule/memory.py:13-16 _can_plan excludes held_bufs
  // from the arena, so planned bufs naturally die at end-of-schedule.
  cpu_buf_clear_preserved_arena_views(m.cpu_wm);
  cpu_buf_pool_rollback_with_preserve(m.cpu_wm);
  thvm_metal_buf_pool_rollback_with_preserve(m.metal_wm);
  thvm_realize_fwd_reclaim();
  // Free this realize's fp8->bf16 cast single-use transients (the matmul that
  // consumed each has fired).  Runs AFTER fwd_reclaim's heap-rooted preserve so
  // we unhook + decref buffers that scan would otherwise pin forever.
  thvm_free_fp8_transients(term_tag(res) == TAG_TEN ? (u32)term_val(res) : 0);
  cpu_buf_clear_preserved(m.cpu_wm);
  cpu_buf_clear_freeable(m.cpu_wm);
  thvm_metal_buf_clear_preserved(m.metal_wm);
  // mark_gc_preserve marks below-watermark buffers too; under capture the
  // mark-park sweep consumes those bits, so clear table-wide (mirror of
  // fwd_reclaim's clear_preserved(1)) or a buffer preserved once stays
  // "preserved" (stale) at every later sweep and never parks.
  if (jit_is_capturing()) thvm_metal_buf_clear_preserved(1);
#ifdef THVM_HAS_CUDA
  cuda_buf_clear_preserved_arena_views(m.cuda_wm);
  cuda_buf_pool_rollback_with_preserve(m.cuda_wm);
  cuda_buf_clear_preserved(m.cuda_wm);
  // Opt-in sweep: drop the preserve bits TABLE-WIDE now that the CUDA
  // rollback has consumed them, so the next realize's sweep sees fresh
  // marks (mirror of the Metal flow's clear_preserved(1) after its sweep;
  // doing this before the rollback wiped live marks and corrupted results).
  if (cuda_fwd_reclaim_enabled()) cuda_buf_clear_preserved(1);
#endif

  // Auto-trigger Cheney collection once the dyn heap crosses a
  // configurable fraction of from-space.  The result Term is added
  // to the root set; everything else WL holds is reached through
  // the EXTERN_PIN_HANDLES side table (extern_pin_handle_set on
  // every TTerm wrap), so the C-side pin table is authoritative
  // post-GC.  WL's ttermRaw refreshes through the handle on every
  // read, so cached raw Term integers can't go stale.
  // THVM_GC_KB overrides the trigger threshold (in KB of heap; one
  // cell = 8B).
  thvm_realize_maybe_gc(&res);

  // Kernel-arena GC: free per-kernel heap arrays + decref output
  // TenDescs for kernels no longer reachable from any pinned Term.
  // Bounds KERNELS_NEXT growth across long training loops; without
  // this, each Adam step adds ~5K kernels on LeNet, hitting
  // KERNELS_CAP after ~50 steps.
  kernel_gc_sweep(res);

  // Cross-realize loc -> tid cache: scoped to ONE realize call so a
  // forward intermediate emitted as a kernel mid-pass stays reachable
  // for sibling children inside the same materialize loop (the
  // multi-root grad share that drove the cache addition), but does
  // NOT survive the pool-rollback; whose freelist push would alias
  // a future allocation to the cached tid and corrupt subsequent
  // grad reads (BN-grad NaN repro).  Mirrors tinygrad's per-schedule
  // _realize_cache lifetime: the cache lives only inside one
  // run_rangeify call.
  materialized_loc_clear();
  materialized_loc_scope_leave();
  xpass_cc_reset();
  // This realize rewrote nodes in place over buffers its rollback freed.
  uop_mov_cache_reset();

  CURRENT_CTX->default_device = m.device;
  if (realize_stale_fire_failed() || realize_dead_device_failed() || realize_kernel_failed()) {
    return 0;
  }
  return res;
}

static Term realize_roots(Term const *roots, u32 n, u32 label);

fn Term thvm_realize(Term expr) {
  HOT_REALIZE_CALLS++;
  realize_error_clear();
  (void)kernel_stale_fire_take();
  REALIZE_DEAD_DEVICE = -1;
  expr = thvm_realize_low_space(expr);
  // TEN short-circuit: a Term that's already a TAG_TEN (typical when
  // the user holds onto a TTerm wrapper and re-realizes it) has no
  // remaining compute; skip the wnf+materialize loop entirely so
  // we don't bump kernel_alloc on a no-op.  term_resolve handles
  // VAR-SUB / ALO chains pointing at a TEN.
  Term resolved = term_resolve(expr);
  if (term_tag(resolved) == TAG_TEN) return resolved;
  // An empty result has nothing to compute, as tinygrad schedules no kernel
  // for an empty buffer: a fresh one of its shape and dtype.  Lowering it would
  // reach a zero-size chained view the CPU dispatch cannot gather.
  {
    Shape es;
    u32   edt = DT_FP32;
    if (term_tag(resolved) == TAG_UOP && term_shape_in(resolved, 0, &es) && shape_numel(es) == 0
        && term_dtype_in(resolved, 0, &edt)) {
      return term_new(0, TAG_TEN, edt, tensor_alloc(CURRENT_BACKEND, es, edt));
    }
  }
  // CTR-bundle short-circuit: dispatch to the multi-root entry so
  // every child shares one materialize pass + one buffer-pool
  // boundary.  Per-param TAdam ASSIGNs land here.  Returns 0 when the
  // bundle's roots form an assign cycle (see thvm_realize_error).
  if (term_tag(resolved) == TAG_CTR) return thvm_realize_many(resolved);
  // A read of a buffer state the root also overwrites realizes from a copy
  // taken in an earlier root (realize_waves_hoist), as a bundle.
  if (realize_waves_hoist(&resolved, 1, 0, 0, NULL)) {
    Term res = realize_roots(&resolved, 1, 0);
    return res != 0 ? term_ctr_at(res, 0) : 0;
  }

  // Device routing (tinygrad's "the device is in the graph"): realize the
  // graph on the device its leaves place it on (term_device_in), not a
  // global session backend.  A uniform-device graph; all leaves COPY'd
  // to one device; realizes wholly on that backend; default_device is
  // scoped for THIS call and restored at the single return below, so a
  // CPU-default session realizes a Metal-placed graph on Metal with no
  // DEV= switch.  dev < 0 (no device in the graph) keeps the session
  // default.  Mixed-device graphs report their first-found device here;
  // true per-op cross-backend routing is a later phase.
  u32 saved_default_device = CURRENT_CTX->default_device;
  // A COPY at the RESULT copies the output to a device; the COMPUTE still runs
  // on its SRC's device, and materialize_copy lowers the output transfer to a
  // fire-time cross-backend ASSIGN.  Route the realize to the COMPUTE device
  // (unwrap the output COPY), NOT the COPY's output TARGET: otherwise a CPU-src
  // graph whose result is TToDevice'd to Metal would allocate its CPU-compute
  // intermediates (e.g. const_to_tendesc scalars) on Metal, and a Metal buf id
  // read as the same-numbered CPU buffer yields wrong data.  Uniform-device
  // graphs (all leaves already on the target) are unaffected: term_device_in of
  // the unwrapped src still finds that device.
  Term route_term = resolved;
  while (term_tag(route_term) == TAG_UOP && term_ext(route_term) == UOP_COPY) {
    route_term = term_resolve(heap_read(term_val(route_term) + 0));
  }
  i32 want_device = term_device_in(route_term);
  if (want_device >= 0 && want_device != (i32)saved_default_device) {
    if (realize_device_failed(want_device)) {
      return 0;
    }
    CURRENT_CTX->default_device = (u32)want_device;
  }

  RealizeMarks marks = realize_begin(saved_default_device);

  // wnf is the only reducer; `nf` is the inspector primitive (see
  // wnf/nf.c), NOT in this hot path.
  //   - wnf walks the head to WHNF using local SUB-bit substitution
  //     (heap_subst_var); O(1) per fire, no global heap_replace
  //     cascade.  TAG_REF / TAG_ALO unfold lazily.
  //   - When wnf finishes WHNF on a UOP it ALSO recursively drives
  //     every active child (DP1_GRAD / nested ASSIGN / nested KERNEL
  //     / DUP-projection inside UOP) via `uop_drive_inner_actives`
  //     (see src/interact/uop_grad.c).  Equivalent to tinygrad
  //     `.backward()`: a depth-first drive of every chain-rule
  //     projection in the live result graph, using wnf's own
  //     local-substitution semantics.
  //   - materialize compiles whatever lazy UOP compute survived.
  //     Materialize is graph -> kernel compile, NEVER fires
  //     interactions.
  // wnf<->materialize fixpoint loop (same shape + guard as
  // thvm_realize_many), run until a pass makes no progress.  Iteration 0's wnf drives every interaction;
  // including the FULL chain-rule backward; on the kernel-free tensor
  // graph, so the complete forward+backward sink emerges before any
  // kernel exists (an activation shared by forward and a backward
  // adjoint stays a single hash-consed node, and grad never descends
  // into a kernel's source_uop).  Materialize then compiles that sink
  // and the next iteration's wnf fires it.
  //
  // The loop is required for the assign->compute->assign chain: an
  // ASSIGN whose src is a compute
  // reading a PRIOR assign's mutated buffer (e.g. y := (w := w+x) * x)
  // cannot materialize until that prior assign has fired, which needs
  // its own materialize+wnf first.  One pass left the outer compute
  // stranded as a live UOP (the assign's dst never updated).  The
  // fixpoint guard; no new kernel emitted AND no interaction fired;
  // bounds the loop and keeps a converged forward/backward graph at the
  // same two effective passes it always took.  It is the only bound: a
  // chain of writes that each wait for the one before (py's x[0] += 1
  // repeated) takes a pass per write, and a loop cut short returns the
  // chain half done, whose next realize fires the landed writes again.
  Term res = expr;
  u32 kn_at_call_start = KERNELS_NEXT;
  int iters_used = 0;
  for (int iter = 0;; iter++) {
    u32 kn0   = KERNELS_NEXT;
    u64 itrs0 = ITRS;
    u64 dr0   = MATERIALIZE_WRITES_RESOLVED;
    // Cold-start lever: parallel-compile every kernel the prior iteration's
    // materialize emitted BEFORE this wnf fires them one-at-a-time.  Without
    // this, each kernel's first dispatch blocks on its own serial clang
    // (~0.3s x N kernels = the bulk of cold-forward wall); the parallel
    // posix_spawn pool collapses that to one ncores-wide pass, and the
    // dispatch below then hits the populated dylib cache (no recompile).
    // Idempotent + cache-keyed, so calling it with the growing kernel range
    // every iteration is safe.
    cpu_jit_precompile_range(kn_at_call_start, KERNELS_NEXT);
    // Same cold-start lever on Metal: parallel-compile every tile kernel's
    // MSL->AIR + PSO before the serial wnf dispatch fires them one-at-a-time
    // (each lazy compile is ~1.5s of newLibraryWithSource: on cold start).
    // No-op stub off Metal; THVM_METAL_JIT_PARALLEL=0 disables.
    thvm_metal_precompile_range(kn_at_call_start, KERNELS_NEXT);
    u32 stuck0 = wnf_stuck_open();
    res = wnf(res);
    wnf_stuck_close(stuck0);
    // Count cross-subgraph consumers over the whole live graph before
    // materialize so the arena planner won't recycle a buf read by a
    // sibling subgraph.  Re-populated each iteration (the graph can grow
    // across the fixpoint loop); xpass_cc_populate resets first.
    xpass_cc_populate(res);
    Term mat = thvm_materialize(res);
    iters_used = iter + 1;
    if (KERNELS_NEXT == kn0 && ITRS == itrs0 && MATERIALIZE_WRITES_RESOLVED == dr0) {
      res = mat;
      break;
    }
    kernel_compute_consumer_counts();
    res = mat;
  }
  cpu_jit_precompile_range(kn_at_call_start, KERNELS_NEXT);
  thvm_metal_precompile_range(kn_at_call_start, KERNELS_NEXT);
  u32 stuck0 = wnf_stuck_open();
  res = wnf(res);
  wnf_stuck_close(stuck0);
  if (getenv("THVM_KCNT")) {
    fprintf(stderr, "DBG realize emit: %u kernels in %d iters\n",
            KERNELS_NEXT - kn_at_call_start, iters_used);
  }

  return realize_end(marks, res);
}

// A wave is done once every root in it is a TAG_TEN, so the next wave's
// writes may start: wnf fires a kernel's producers depth-first, and a
// root that turned into a cached TEN before its kernel fired is reached
// by a same-wave root that is not a TEN until that kernel fires.
static int realize_wave_done(Term const *all, u32 lo, u32 hi) {
  for (u32 p = lo; p < hi; p++) {
    if (term_tag(all[p]) != TAG_TEN) return 0;
  }
  return 1;
}

// realize_waves_hoist over the bundle src[0..*nt) (n roots, then the copies so
// far); the new copies are appended and *nt grows.
static Term *realize_roots_hoist(Term *src, u32 n, u32 *nt, int cross) {
  Term *extra = NULL;
  u32   m     = realize_waves_hoist(src, n, *nt - n, cross, &extra);
  if (m == 0) return src;
  Term *grown = (Term *)realloc(src, (size_t)(*nt + m) * sizeof(Term));
  if (grown == NULL) {
    thvm_fatal("realize_many: out of memory for the bundle's roots");
  }
  memcpy(grown + *nt, extra, (size_t)m * sizeof(Term));
  free(extra);
  *nt += m;
  return grown;
}

// Multi-root realize: caller bundles N independent root Terms in a
// TAG_CTR; we run a single materialize + wnf loop over the bundle so
// shared forward kernels dedup across roots, then drive each child
// through wnf to fire any side-effecting nodes (UOP_ASSIGN, etc.).
//
// Bundling parameter updates into one realize lets the forward DAG
// materialize see every per-param backward chain in the same pass and
// emit each shared forward kernel once.  Tinygrad analogue:
// `loss.realize(*opt.schedule_step())` fires the whole step in one
// scheduler pass.
//
// Roots that read a buffer's prior state must finish before another
// root's ASSIGN overwrites it (realize_waves: tinygrad's WAR edges, at
// root granularity), and such a read under the overwrite's own root is
// first copied in an earlier root (realize_waves_hoist), as are the reads
// that close a cycle between roots.  The fixpoint
// loop runs wave by wave, wnf'ing and materializing only the released
// roots: materialize compiles nested ASSIGN srcs in place
// (materialize_inner_assigns), so an unreleased root must not be touched
// early.  The loc -> tid cache, fire scope and pool watermarks span every
// wave.  Returns a bundle of the n roots' results, or 0, with
// thvm_realize_error set, when the roots' WAR edges form a cycle no copy
// breaks (tinygrad raises "cycle detected in assign graph",
// schedule/__init__.py:82).
static Term realize_roots(Term const *roots, u32 n, u32 label) {
  RealizeMarks marks = realize_begin(CURRENT_CTX->default_device);
  Term *src = (Term *)malloc((size_t)n * sizeof(Term));
  if (src == NULL) {
    thvm_fatal("realize_many: out of memory for the bundle's roots");
  }
  memcpy(src, roots, (size_t)n * sizeof(Term));
  u32 nt = n;
  src = realize_roots_hoist(src, n, &nt, 0);
  Term *all      = (Term *)malloc((size_t)nt * sizeof(Term));
  u32  *order    = (u32 *)malloc((size_t)nt * sizeof(u32));
  u32  *wave_end = (u32 *)malloc((size_t)nt * sizeof(u32));
  if (all == NULL || order == NULL || wave_end == NULL) {
    thvm_fatal("realize_many: out of memory for the bundle's roots");
  }
  u8   has_assign = 0;
  u32 n_waves = realize_waves(src, nt, n, order, wave_end, &has_assign);
  if (n_waves == 0) {
    // A cycle between roots: copy the reads that close it, and order again.
    u32 nt0 = nt;
    src = realize_roots_hoist(src, n, &nt, 1);
    if (nt != nt0) {
      all      = (Term *)realloc(all, (size_t)nt * sizeof(Term));
      order    = (u32 *)realloc(order, (size_t)nt * sizeof(u32));
      wave_end = (u32 *)realloc(wave_end, (size_t)nt * sizeof(u32));
      if (all == NULL || order == NULL || wave_end == NULL) {
        thvm_fatal("realize_many: out of memory for the bundle's roots");
      }
      n_waves = realize_waves(src, nt, n, order, wave_end, &has_assign);
    }
  }
  if (n_waves == 0) {
    snprintf(REALIZE_ERROR, sizeof REALIZE_ERROR,
             "realize_many: cycle detected in assign graph");
    free(src);
    free(all);
    free(order);
    free(wave_end);
    (void)realize_end(marks, 0);
    return 0;
  }
  for (u32 p = 0; p < nt; p++) all[p] = src[order[p]];
  free(src);

  u32 kn_at_call_start = KERNELS_NEXT;

  Term mat   = 0;
  int iters_used = 0;
  int kcnt_dbg = (getenv("THVM_KCNT") != NULL);
  if (kcnt_dbg && has_assign) fprintf(stderr, "DBG realize_many waves: %u\n", n_waves);
  u32 lo = 0;
  for (u32 w = 0; w < n_waves; w++) {
    u32 hi = wave_end[w];
    for (;;) {
      u32 kn0   = KERNELS_NEXT;
      u64 itrs0 = ITRS;
      u64 dr0   = MATERIALIZE_WRITES_RESOLVED;
      // Cold-start lever: parallel-compile the prior iteration's emitted
      // kernels before the per-child wnf below fires them serially (see
      // thvm_realize for the full rationale).  Idempotent + cache-keyed.
      cpu_jit_precompile_range(kn_at_call_start, KERNELS_NEXT);
      thvm_metal_precompile_range(kn_at_call_start, KERNELS_NEXT);
      // wnf is a no-op on a CTR (passive), so drive each child to
      // fire its kernels / ASSIGNs.  Materialize then walks the
      // released bundle, sharing forward-kernel dedup across roots.
      u32 stuck0 = wnf_stuck_open();
      for (u32 p = lo; p < hi; p++) all[p] = wnf(all[p]);
      wnf_stuck_close(stuck0);
      Term wnf_ctr = term_new_ctr(label, all, nt);
      // Count cross-subgraph consumers over the whole bundle (after every
      // child's wnf has driven its backward) so the arena planner sees a
      // forward activation shared by sibling grad targets.  Re-populated
      // each iteration: the backward graph can grow across the fixpoint
      // loop, so a once-at-iter-0 walk would miss late-emerging shared
      // consumers (see xpass_cc_populate).  Unreleased roots count too:
      // a later wave reads what this wave caches.  Roots sit in execution
      // order, so a released root is never the last reader of a buffer
      // an unreleased one still needs.
      xpass_cc_populate(wnf_ctr);
      mat = thvm_materialize(hi == nt ? wnf_ctr : term_new_ctr(label, all, hi));
      for (u32 p = lo; p < hi; p++) all[p] = term_ctr_at(mat, p);
      if (kcnt_dbg) {
        fprintf(stderr, "DBG realize_many iter %d: emitted %u kernels (ITRS+%llu)\n",
                iters_used, KERNELS_NEXT - kn0, (unsigned long long)(ITRS - itrs0));
      }
      iters_used++;
      if (KERNELS_NEXT == kn0 && ITRS == itrs0 && MATERIALIZE_WRITES_RESOLVED == dr0) break;
      kernel_compute_consumer_counts();
      if (n_waves > 1 && realize_wave_done(all, lo, hi)) break;
    }
    lo = hi;
  }
  Term res = mat;
  if (n_waves > 1 || nt != n) {
    Term *out = (Term *)malloc((size_t)nt * sizeof(Term));
    if (out == NULL) {
      thvm_fatal("realize_many: out of memory for the bundle's roots");
    }
    for (u32 p = 0; p < nt; p++) out[order[p]] = all[p];
    res = term_new_ctr(label, out, n);
    free(out);
  }
  free(all);
  free(order);
  free(wave_end);
  if (kcnt_dbg) {
    fprintf(stderr, "DBG realize_many emit: %u kernels in %d iters (%u children)\n",
            KERNELS_NEXT - kn_at_call_start, iters_used, nt);
  }

  return realize_end(marks, res);
}

fn Term thvm_realize_many(Term ctr_term) {
  HOT_REALIZE_CALLS++;
  realize_error_clear();
  (void)kernel_stale_fire_take();
  REALIZE_DEAD_DEVICE = -1;
  ctr_term = thvm_realize_low_space(ctr_term);
  if (term_tag(ctr_term) != TAG_CTR) return thvm_realize(ctr_term);
  u32 n = term_ctr_n(ctr_term);
  if (n == 0) return ctr_term;
  Term *roots = (Term *)malloc((size_t)n * sizeof(Term));
  if (roots == NULL) {
    thvm_fatal("realize_many: out of memory for the bundle's roots");
  }
  for (u32 i = 0; i < n; i++) roots[i] = term_ctr_at(ctr_term, i);
  Term res = realize_roots(roots, n, term_ext(ctr_term));
  free(roots);
  return res;
}
