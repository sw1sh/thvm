// src/aot/halloc.c -- halloc.h's per-thread chunk: its bounds, and taking and
// returning one.

#include "halloc.h"

__thread u64 aot_tl_chunk_lo = 0;
__thread u64 aot_tl_chunk_hi = 0;

// heap_next goes from `from` to `to` unless another allocation moved it.
static void aot_heap_next_back(u64 from, u64 to) {
  __atomic_compare_exchange_n(&CURRENT_CTX->heap_next, &from, to, 0,
                              __ATOMIC_RELAXED, __ATOMIC_RELAXED);
}

// A new chunk with room for `size` cells.  As in heap_alloc, the cells past the
// heap's end are no one's and a refused request takes nothing.
fn void aot_heap_chunk(u64 size) {
  u64 end = heap_end();
  if (end > AOT_HEAP_LOC_END) {
    end = AOT_HEAP_LOC_END;
  }
  u64 cells = size > AOT_HEAP_CHUNK_CELLS ? size : AOT_HEAP_CHUNK_CELLS;
  u64 lo    = (u64)__atomic_fetch_add(&CURRENT_CTX->heap_next, cells, __ATOMIC_RELAXED);
  u64 hi    = lo + cells;
  if (lo + size > end) {
    aot_heap_next_back(hi, lo);
    thvm_fatal("aot_heap_alloc: the heap is exhausted");
  }
  if (hi > end) {
    aot_heap_next_back(hi, end);
    hi = end;
  }
  aot_tl_chunk_lo = lo;
  aot_tl_chunk_hi = hi;
}

// The end of a run: what is left of the chunk goes back.
fn void aot_heap_tl_release(void) {
  aot_heap_next_back(aot_tl_chunk_hi, aot_tl_chunk_lo);
  aot_heap_tl_reset();
}
