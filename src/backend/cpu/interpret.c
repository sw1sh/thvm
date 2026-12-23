// backend/cpu/interpret.c - the CPU dispatch ladder: BLAS, then the C JIT, then
// the UOp walker (uop_walk.c) as the last rung.

// Defined in blas.c, jit.c, custom.c and uop_walk.c, included after this file.
fn int cpu_blas_dispatch       (KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id);
fn int cpu_jit_dispatch        (KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id);
fn int cpu_custom_dispatch     (KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id);
fn int cpu_uop_walk            (KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id);
fn char const *cpu_uop_walk_last_decline(void);

// Dispatches no rung completed, whose output holds no result (a walk that
// declined partway may have written part of it).
static u64 CPU_DISPATCH_NO_RUNG;

fn u64 cpu_dispatch_no_rung_count(void) {
  return CPU_DISPATCH_NO_RUNG;
}

// Returns -1 when no rung ran.
fn int cpu_dispatch_kernel(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  // A raw injected kernel has no lift to classify, and its arguments are
  // contiguous leaves.
  if (kernel_is_custom(ke)) {
    return cpu_custom_dispatch(ke, in_buf_ids, out_buf_id);
  }
  u32 kid = (u32)(ke - KERNELS);
  u64 t0  = cg_now_us();
  // BLAS first: cblas runs a matmul-shaped kernel 10-100x faster than the
  // JIT-compiled loops.
  int blas_kind = cpu_blas_dispatch(ke, in_buf_ids, out_buf_id);
  if (blas_kind) {
    cg_profile_record(kid, (KDispatchKind)blas_kind, cg_now_us() - t0);
    return 0;
  }
  // The C JIT runs a kernel 10-50x faster than the walker, which takes the
  // kernels it declines.
  if (cpu_jit_dispatch(ke, in_buf_ids, out_buf_id)) {
    cg_profile_record(kid, KDISPATCH_JIT, cg_now_us() - t0);
    return 0;
  }
  if (cpu_uop_walk(ke, in_buf_ids, out_buf_id)) {
    cg_profile_record(kid, KDISPATCH_INTERPRETER, cg_now_us() - t0);
    return 0;
  }
  cg_profile_record(kid, KDISPATCH_NONE, cg_now_us() - t0);
  CPU_DISPATCH_NO_RUNG++;
  fprintf(stderr,
          "thvm: CPU kernel kid=%u n_inputs=%u ran no dispatch rung "
          "(walker: %s); its output holds no result\n",
          kid, ke->n_inputs, cpu_uop_walk_last_decline());
  return -1;
}
