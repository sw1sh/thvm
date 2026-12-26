// schedule/kernel_gc.c -- buffer-liveness sweep over the KernelEntry
// arena.  Frees the per-kernel input_* heap arrays for every kernel
// whose output buffer was released by cpu_buf_pool's rollback at end
// of realize.  Bounds the per-kernel input memory growth across long
// training loops -- without this each Adam step adds ~2.5K kernels'
// worth of input arrays which never shrink.
//
// We do NOT release the output TenDesc itself (no tensor_release)
// and we do NOT recycle slot ids (no freelist pop in kernel_alloc):
// kid references survive in heap UOP_KERNEL terms, and a future
// realize that touches a still-pinned TenDesc could DFS-fire its
// producer kid.  Freeing only the input arrays keeps the arena
// bounded.  A re-fire of a stripped kernel would read freed inputs: it is
// a stale reference, so the slot is marked `stripped` and
// kernel_fire_by_id fails the realize instead of running it.
//
// Liveness signal: CPU_BUFS[buf_id].refcount.  After
// cpu_buf_pool_rollback_with_preserve runs (in thvm_realize), a
// non-preserved owning buf has been pushed to the cpu_buf freelist
// with refcount=0, and a non-preserved external buf has been
// cpu_buf_free'd.  Both produce refcount==0 -- a robust "this
// buffer is no longer reachable from any preserved root" signal
// regardless of whether the surface UOP graph happens to mention
// the kernel's output.
//
// Wired into thvm_realize after each user-facing realize so the
// arena stays bounded across N_STEPS.

// Kernel-arena GC: strip per-kernel program/input arrays for kernels
// whose output buffer was released by the cpu_buf pool rollback.
// Returns the number of kernels stripped.  Wired into thvm_realize
// so the per-kernel array memory stays bounded across long training
// loops (M4 of the beautiful-mnist parity arc).  The header above says
// why slot ids are intentionally NOT recycled.
fn u32 kernel_gc_sweep(Term result) {
  (void)result;
  if (KERNELS_NEXT <= 1) return 0;
  // Metal-active builds have CPU_BUFS == NULL; nothing to sweep.
  if (CPU_BUFS == NULL) return 0;

  u32 freed = 0;
  for (u32 kid = 1; kid < KERNELS_NEXT; kid++) {
    KernelEntry *ke = &KERNELS[kid];
    // Already-stripped slot (idempotent across multiple sweeps).  The flag,
    // not empty input arrays: a fill (a realized zeros) has no inputs, and
    // skipped it kept its producer link and re-fired over every assign.
    if (ke->stripped) continue;
    if (ke->output_tid == 0 || ke->output_tid >= TENS_NEXT) continue;
    Backend *b   = TENS[ke->output_tid].backend;
    u32      buf_id = TENS[ke->output_tid].buf_id;
    // buf_id == 0 means the TenDesc was already released; treat as dead.
    // Liveness must be keyed off the OUTPUT's OWN backend buffer table:
    // CUDA/Metal buf_ids index their own CUDA_BUFS/Metal tables, so the
    // old CPU_BUFS[buf_id] read inspected an unrelated slot and never saw
    // a live GPU boundary -- its producer_kid then stayed set, the depth-
    // first fire recomputed it across realizes, and the cross-realize JIT
    // dedup diverged (forward re-fires, the optimizer reads stale grad
    // buffers, replay loss freezes at capture-time).  After pool rollback,
    // freed bufs sit at refcount==0 (freelist push or buf_free both leave
    // them there), so a positive refcount means committed-and-preserved.
    int alive = 0;
    if (b != NULL && b->buf_refcount != NULL && buf_id != 0) {
      alive = (b->buf_refcount(buf_id) > 0);
    }
    if (alive) {
      // The output buffer survived this realize's pool rollback, so it
      // is a committed leaf for subsequent passes.  Detach its producer
      // kid: a later reuse must read the preserved buffer directly, not
      // re-fire (recompute) the producer chain.  The chain's dead
      // intermediates are stripped by this same sweep, so a re-fire
      // would recompute from freed buffers and yield wrong values.
      // Mirrors tinygrad replacing a realized tensor's lazydata with a
      // BUFFER leaf.  A kernel that never dispatched (materialized for a
      // later fire) has written nothing, so its link stays.
      if (ke->dispatched) {
        TENS[ke->output_tid].producer_kid = 0;
      }
      // An in-place store's output is its assign's target, which outlives it:
      // the kernel is dead once no root reaches its term, when the output it
      // replaced would have died (materialize_store_target).
      if (!ke->stores_target || !ke->dispatched || ke->captures != 0 || gc_mark_kernel_reached(kid)) {
        continue;
      }
    }
    // Buffer is dead.  Only the CPU sweep strips input arrays here; other
    // backends keep their kernels inspectable for their own teardown.
    if (b != &CPU_BACKEND) {
      continue;
    }
    // A kernel without inputs re-fires from nothing, so it stays live.
    if (ke->n_inputs == 0) {
      continue;
    }
    // Buffer is dead.  Strip the input arrays; leave output_tid
    // pointing at the (now-empty) TenDesc so existing kid
    // references on the heap can resolve without faulting.
    kernel_free_arrays(ke);
    ke->stripped = 1;
    freed++;
  }
  // A view of a kernel output (a reshape the realize returned, the
  // aliases view_resolve hands out) is its own TenDesc with a copy of
  // the producer kid; detaching only the output tid above left it
  // attached, so a later read through the view re-fired the producer
  // over stripped upstream kernels and overwrote the committed buffer.
  // A view of a buffer that survived holds committed bytes, as the
  // output tid does.
  for (u32 t = 1; t < TENS_NEXT; t++) {
    u32 kid = TENS[t].producer_kid;
    if (kid == 0 || kid >= KERNELS_NEXT) {
      continue;
    }
    u32 otid = KERNELS[kid].output_tid;
    if (otid == t || otid == 0 || otid >= TENS_NEXT || !KERNELS[kid].dispatched) {
      continue;
    }
    Backend *b = TENS[t].backend;
    u32 bid = TENS[t].buf_id;
    if (b == NULL || b != TENS[otid].backend || bid == 0 || bid != TENS[otid].buf_id) {
      continue;
    }
    if (b->buf_refcount != NULL && b->buf_refcount(bid) > 0) {
      TENS[t].producer_kid = 0;
    }
  }
  return freed;
}
