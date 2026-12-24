// schedule/kernel_lift.c - the storage of a KernelUopLift (thvm.h), which
// emit_kernel_for_boundary (materialize.c) fills.

fn void kernel_lift_reserve(KernelUopLift *lift, u32 needed) {
  if (needed <= lift->in_cap) {
    return;
  }
  u32 new_cap = lift->in_cap == 0 ? KERNEL_INIT_INPUT : lift->in_cap * 2;
  while (new_cap < needed) {
    new_cap *= 2;
  }
  Term *grown = (Term *)realloc(lift->in_bufs, (size_t)new_cap * sizeof(Term));
  if (grown == NULL) {
    thvm_fatal("kernel_lift_reserve: out of memory");
  }
  for (u32 i = lift->in_cap; i < new_cap; i++) {
    grown[i] = 0;
  }
  lift->in_bufs = grown;
  lift->in_cap  = new_cap;
}

fn void kernel_lift_release(KernelUopLift *lift) {
  free(lift->in_bufs);
  lift->in_bufs    = NULL;
  lift->in_cap     = 0;
  lift->n_inputs   = 0;
  lift->store_root = 0;
  lift->out_buf    = 0;
}
