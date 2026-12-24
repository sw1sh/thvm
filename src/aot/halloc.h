// src/aot/halloc.h -- per-thread bump allocator for the AOT (ahead-of-time)
// runtime: one atomic on heap_next per chunk instead of one per continuation
// cell or CTR, like Bend2's tl_hp / tl_he
// (external/TinyHVM/resources/gists/par_tree_sum_bend2_compiled.c:82).  A header of
// its own because cont.c, included before worker.c, allocates through it.

#ifndef THVM_AOT_HALLOC_H
#define THVM_AOT_HALLOC_H

#include "../thvm.h"

#define AOT_HEAP_CHUNK_CELLS  65536u   // 512 KB per chunk
#define AOT_HEAP_LOC_END      0x7FFFFFFFu   // a return slot holds a 31-bit loc

extern __thread u64 aot_tl_chunk_lo;
extern __thread u64 aot_tl_chunk_hi;

fn void aot_heap_chunk(u64 size);

static inline u64 aot_heap_alloc(u64 size) {
  if (aot_tl_chunk_lo + size > aot_tl_chunk_hi) {
    aot_heap_chunk(size);
  }
  u64 at = aot_tl_chunk_lo;
  aot_tl_chunk_lo += size;
  return at;
}

// Each run starts with this: the caller's chunk may predate a heap reset.
// Spawned workers start with zeroed bounds and end with their run.
static inline void aot_heap_tl_reset(void) {
  aot_tl_chunk_lo = 0;
  aot_tl_chunk_hi = 0;
}

#endif  // THVM_AOT_HALLOC_H
