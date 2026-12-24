// jit/plan.c - one arena for the temporaries of a captured call.
//
// tinygrad plans the memory of a whole captured call at once (engine/jit.py
// jit_lower, schedule/memory.py:24-59): a buffer lives from the first captured
// op that touches it to the last, and buffers that never live together share
// bytes.  Recording cannot do this, as only the end of the call shows which
// realize reads a value last.
//
// For captures that run on the CPU alone, where every op finds its buffers'
// storage through CPU_BUFS as it runs: a temporary keeps its id and moves into
// the arena, so the captured ops stay as they are.  Metal and CUDA reuse whole
// buffers instead (jit_capture_pack_replay_temporaries).

typedef struct {
  u32 first, last;   // op positions from 1; first 0: not a temporary
  u32 next;          // the next buffer whose life ends at the same op
  u8  held;
  u64 off;           // its place in the arena
} JitLife;

// Op `at` touches buffer `id`.  One whose first touch is not the kernel that
// makes it brings bytes from before the call and is held.
static void jit_plan_touch(JitLife *of, u32 id, u32 at, int makes) {
  if (id == 0 || id >= CPU_BUFS_NEXT) return;
  if (of[id].first == 0) {
    of[id].first = at;
    of[id].held |= !makes;
  }
  of[id].last = at;
}

static void jit_plan_hold(JitLife *of, u32 id) {
  if (id < CPU_BUFS_NEXT) of[id].held = 1;
}

// Every buffer's life over the ops a replay runs; 0 when one is not on the CPU.
static int jit_plan_lives(JitCapture const *c, JitLife *of) {
  for (u32 i = 0; i < c->n_ops; i++) {
    JitCaptureOp const *op = &c->ops[i];
    u32 at = i + 1;
    if (op->replay_skip) continue;
    switch (op->kind) {
      case JIT_OP_DISPATCH: {
        if (jit_dispatch_output_backend(op) != &CPU_BACKEND) return 0;
        KernelEntry const *ke  = &KERNELS[op->kid];
        u32 const         *ids = op->heap_in_buf_ids != NULL ? op->heap_in_buf_ids : op->in_buf_ids;
        int raw = jit_dispatch_op_custom(op);
        for (u32 j = 0; j < op->n_inputs; j++) {
          jit_plan_touch(of, ids[j], at, 0);
          if (raw) jit_plan_hold(of, ids[j]);
        }
        // An assign's target is no new buffer.
        jit_plan_touch(of, op->out_buf_id, at, !raw && !ke->stores_target
                       && TENS[ke->output_tid].buf_id == op->out_buf_id);
        break;
      }
      case JIT_OP_ASSIGN: {
        u32 dst = op->assign_dst_tid, src = op->assign_src_tid;
        if (dst == 0 || dst >= TENS_NEXT || TENS[dst].backend != &CPU_BACKEND) return 0;
        if (src == 0 || src >= TENS_NEXT || TENS[src].backend != &CPU_BACKEND) return 0;
        jit_plan_touch(of, op->assign_src_buf != 0 ? op->assign_src_buf : TENS[src].buf_id, at, 0);
        jit_plan_touch(of, op->assign_dst_buf != 0 ? op->assign_dst_buf : TENS[dst].buf_id, at, 0);
        break;
      }
      case JIT_OP_GATHER:
        if ((Backend *)op->gather_backend != &CPU_BACKEND) return 0;
        jit_plan_touch(of, op->gather_src_buf, at, 0);
        jit_plan_touch(of, op->gather_dst_buf, at, 0);
        break;
    }
  }
  return 1;
}

// tinygrad's held_bufs (engine/jit.py:161): what the host can still read, the
// declared inputs, and another capture's buffers.  0 when the host's could not
// be found.
static int jit_plan_hold_all(u32 slot, JitLife *of, Term const *roots, u32 n_roots) {
  JitCapture const *c = &JIT_CAPTURES[slot];
  for (u32 k = 0; k < c->n_inputs_decl; k++) jit_plan_hold(of, c->input_buf_ids[k]);
  for (u32 s = 1; s < JIT_CAPTURE_NSLOTS; s++) {
    JitCapture const *o = &JIT_CAPTURES[s];
    if (s == slot || !o->in_use) continue;
    for (u32 i = 0; i < o->n_retained; i++) {
      if (o->retained[i].backend == &CPU_BACKEND) jit_plan_hold(of, o->retained[i].buf_id);
    }
  }
  int marked = jit_host_marks_begin(roots, n_roots);
  for (u32 id = 1; id < CPU_BUFS_NEXT; id++) {
    CpuBuf const *b = &CPU_BUFS[id];
    of[id].held |= b->preserved || !b->owns_data || b->data == NULL;
  }
  jit_host_marks_end();
  return marked;
}

// An offset for every temporary (memory.py:40-52), and the arena's size; 0 when
// sharing saves nothing.  ends[p] lists the lives that end at op p.
static u64 jit_plan_offsets(JitCapture const *c, JitLife *of, u32 *ends, TlsfAllocator *t) {
  u64 sum = 0, size = 0;
  for (u32 id = 1; id < CPU_BUFS_NEXT; id++) {
    if (of[id].held) of[id].first = 0;
    if (of[id].first == 0) continue;
    of[id].next       = ends[of[id].last];
    ends[of[id].last] = id;
    sum += tlsf_round_up(CPU_BUFS[id].req_nbytes, TLSF_BLOCK_SIZE);
  }
  // The allocator has a fixed number of blocks, at most two to a live buffer.
  u32 live = 0, most = 0;
  for (u32 at = 1; at <= c->n_ops; at++) {
    for (u32 id = ends[at - 1]; id != 0; id = of[id].next) live--;
    JitCaptureOp const *op = &c->ops[at - 1];
    live += op->kind == JIT_OP_DISPATCH && !op->replay_skip && of[op->out_buf_id].first == at;
    if (live > most) most = live;
  }
  if (most == 0 || 2 * most + 2 > TLSF_BLOCKS_CAP) return 0;

  tlsf_init(t, 2 * sum);
  for (u32 at = 1; at <= c->n_ops; at++) {
    for (u32 id = ends[at - 1]; id != 0; id = of[id].next) tlsf_free(t, of[id].off);
    JitCaptureOp const *op = &c->ops[at - 1];
    if (op->kind != JIT_OP_DISPATCH || op->replay_skip || of[op->out_buf_id].first != at) continue;
    u32 id    = op->out_buf_id;
    of[id].off = tlsf_alloc(t, tlsf_round_up(CPU_BUFS[id].req_nbytes, TLSF_BLOCK_SIZE));
    if (of[id].off == (u64)-1) return 0;
    if (of[id].off + CPU_BUFS[id].req_nbytes > size) size = of[id].off + CPU_BUFS[id].req_nbytes;
  }
  return size < sum ? size : 0;
}

// Plan slot's temporaries, once its inputs are declared (jit_capture_set_inputs)
// and it is pruned; `roots` are the terms the host holds beside its pins.
// Returns the buffers moved.
fn u32 jit_plan(u32 slot, Term const *roots, u32 n_roots) {
  if (slot == 0 || slot >= JIT_CAPTURE_NSLOTS || CPU_BUFS == NULL) return 0;
  JitCapture *c = &JIT_CAPTURES[slot];
  if (!c->in_use || c->n_ops == 0) return 0;
  JitLife       *of   = (JitLife *)calloc(CPU_BUFS_NEXT, sizeof *of);
  u32           *ends = (u32 *)calloc((size_t)c->n_ops + 1, sizeof *ends);
  TlsfAllocator *t    = (TlsfAllocator *)malloc(sizeof *t);
  u32 moved = 0;
  u64 size  = 0;
  if (of != NULL && ends != NULL && t != NULL
      && jit_plan_lives(c, of) && jit_plan_hold_all(slot, of, roots, n_roots)) {
    size = jit_plan_offsets(c, of, ends, t);
  }
  if (size != 0) {
    u32 n = (u32)CPU_BUFS_NEXT;
    for (u32 id = 1; id < n; id++) {
      if (of[id].first != 0) cpu_buf_vacate(id);
    }
    cpu_arena_alloc_inflight_set(1);
    u32 arena = cpu_buf_alloc(size);
    cpu_arena_alloc_inflight_set(0);
    CPU_BUFS[arena].skip_freelist = 1;
    for (u32 id = 1; id < n; id++) {
      if (of[id].first == 0) continue;
      cpu_buf_place(id, arena, of[id].off);
      // The kernel that makes it finds another's bytes, no zeros
      // (jit_replay_zero_first).
      c->ops[of[id].first - 1].replay_zero = 1;
      moved++;
    }
    cpu_buf_decref(arena);
  }
  free(of);
  free(ends);
  free(t);
  return moved;
}
