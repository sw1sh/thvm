// backend/cpu/buf_place.c - move a buffer whose bytes are dead into an arena:
// it keeps its id and refs, and its own storage goes back to the system.

fn void cpu_buf_vacate(u32 buf_id) {
  CpuBuf *b = &CPU_BUFS[buf_id];
  CPU_MEM_LIVE -= CPU_MEM_LIVE >= b->nbytes ? b->nbytes : CPU_MEM_LIVE;
  cpu_buf_storage_free(b->data, b->nbytes);
  b->data      = NULL;
  b->nbytes    = b->req_nbytes;
  b->owns_data = 0;
}

// The vacated buf_id becomes a view at `off` of the arena and holds one ref on
// it, as cpu_buf_alloc_arena_view's does.
fn void cpu_buf_place(u32 buf_id, u32 arena, u64 off) {
  CpuBuf *b = &CPU_BUFS[buf_id];
  CpuBuf *a = &CPU_BUFS[arena];
  b->data          = (u8 *)a->data + off;
  b->parent_buf_id = arena;
  a->jit_pinned   |= b->jit_pinned;
  a->refcount++;
}
