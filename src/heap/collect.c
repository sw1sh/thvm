// heap/collect.c -- Cheney copying GC over two semi-spaces of HEAP.  After a
// realize under heap or device pressure (thvm_realize_maybe_gc) the roots and
// every side table holding Terms are evacuated; tables keyed by loc re-key
// through the forward pointers (an evacuated cell's loc[0], tagged GC_FWD_TAG,
// past TAG_COUNT), and the hash-cons and upload caches are cleared.

#define GC_FWD_TAG 0x7E
#define GC_MARGIN  1024

static int GC_ENABLED    = 0;
static u64 GC_SPACE_SZ   = 0;
static u64 GC_FROM_START = 0;
static u64 GC_FROM_END   = 0;
static u64 GC_TO_START   = 0;
static u64 GC_TO_END     = 0;
static u64 GC_COUNT      = 0;
static u64 HEAP_PERM_USED = 0;   // permanent-tail cells handed out

// THVM_HEAP_CELLS, else HEAP_CAP; an unparseable or out-of-range value falls
// back to HEAP_CAP.
#ifdef THVM_TPTP_EMBEDDED
static u64 g_embedded_heap_cells;
// Set while a completion lane of the in-process TPTP solver collects its own
// part of the embedded heap (gc_embedded_lane_begin), whose top cells
// [g_lane_perm_lo, + g_lane_perm_cells) are the lane's permanent tail.
static int g_embedded_lane_gc;
static u64 g_lane_perm_lo, g_lane_perm_cells;
#endif

static u64 heap_cells_req(void) {
  static u64 cells = 0;
  if (cells == 0) {
    cells = HEAP_CAP;
    const char *e = getenv("THVM_HEAP_CELLS");
    if (e != NULL && *e != '\0') {
      char *end = NULL;
      unsigned long long v = strtoull(e, &end, 0);
      // The 38-bit VAL field bounds an addressable loc; keep a margin below 2^38.
      if (end != NULL && *end == '\0' && v >= (1ULL << 20) && v <= (1ULL << 37)) {
        cells = (u64)v;
      }
    }
  }
  return cells;
}

// THVM_BOOK_CELLS, else BOOK_CAP.  The book heap is mmap-backed, so the large
// default costs no RSS until written.
static u64 book_cells_req(void) {
  static u64 cells = 0;
  if (cells == 0) {
    cells = BOOK_CAP;
    const char *e = getenv("THVM_BOOK_CELLS");
    if (e != NULL && *e != '\0') {
      char *end = NULL;
      unsigned long long v = strtoull(e, &end, 0);
      if (end != NULL && *end == '\0' && v >= (1ULL << 16) && v <= (1ULL << 37)) {
        cells = (u64)v;
      }
    }
  }
  return cells;
}

// Permanent cells past the semi-spaces (THVM_HEAP_PERM_CELLS, default 0).  The
// collector never scans outside from-space, so append-only atom-only nodes a
// run keeps to its end (the --proof trace) cost it nothing here.
static u64 HEAP_PERM_REQ = 0;
// An in-process request instead of setenv, which would slow every uncached
// getenv; it counts only before the heap is first mapped.
fn void thvm_heap_request_perm_cells(u64 cells) { HEAP_PERM_REQ = cells; }

static u64 perm_cells_req(void) {
  static u64 cells = ~0ull;
  if (cells == ~0ull) {
    cells = (HEAP_PERM_REQ <= (1ULL << 30)) ? HEAP_PERM_REQ : 0;
    const char *e = getenv("THVM_HEAP_PERM_CELLS");
    if (e != NULL && *e != '\0') {
      char *end = NULL;
      unsigned long long v = strtoull(e, &end, 0);
      if (end != NULL && *end == '\0' && v <= (1ULL << 30)) cells = (u64)v;
    }
  }
  return cells;
}

#ifndef _WIN32
#include <sys/resource.h>
#endif

// Under a finite address-space limit (ulimit -v, a competition harness's
// memory limit) the arenas shrink to map within 0.6 of it: mmap reserves
// address space, and the defaults (4.6 GB of tensor descriptors alone)
// failed under ulimit -v 6000000 before a run started.  When the defaults
// do not fit, the tensor table and the book heap, which a proof search does
// not use, take a sixteenth of theirs; the heap and its permanent tail share
// what is left, and a search that outgrows a smaller heap ends at the
// engine's heap-full stop.
static u64 heap_as_limit(void) {
  static u64 lim = ~0ull;
  if (lim == ~0ull) {
    lim = 0;
#ifndef _WIN32
    struct rlimit rl;
    if (getrlimit(RLIMIT_AS, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY) {
      lim = (u64)rl.rlim_cur;
    }
#endif
  }
  return lim;
}

// Bytes of the arenas besides the heap, its permanent tail and the book.
static double heap_as_other_bytes(void) {
  return (double)ALO_STATE_CAP * sizeof(AloState) +
         (double)KERNELS_CAP * (sizeof(KernelEntry) + sizeof(void *)) +
         (double)CPU_BUFS_CAP * sizeof(CpuBuf);
}

// 1 when the default arenas do not fit the address-space limit.
static int heap_as_small(void) {
  static int small = -1;
  if (small < 0) {
    u64 lim = heap_as_limit();
    double all = (double)TENS_CAP_MAX * sizeof(TenDesc) + heap_as_other_bytes() +
                 (double)(heap_cells_req() + perm_cells_req() + book_cells_req()) * sizeof(Term);
    small = (lim != 0 && all > 0.6 * (double)lim) ? 1 : 0;
  }
  return small;
}

fn u64 thvm_tens_cap(void) {
  return heap_as_small() ? (TENS_CAP_MAX >> 4) : TENS_CAP_MAX;
}

fn u64 thvm_book_cells(void) {
  u64 c = book_cells_req();
  return heap_as_small() && c > (1ULL << 20) ? (c >> 4) : c;
}

// The share of the requested heap and permanent tail that fits the limit.
static double heap_as_scale(void) {
  static double f = -1.0;
  if (f >= 0.0) {
    return f;
  }
  f = 1.0;
  if (!heap_as_small()) {
    return f;
  }
  double fixed = (double)thvm_tens_cap() * sizeof(TenDesc) +
                 (double)thvm_book_cells() * sizeof(Term) + heap_as_other_bytes();
  double room = 0.6 * (double)heap_as_limit() - fixed;
  double want = (double)(heap_cells_req() + perm_cells_req()) * sizeof(Term);
  if (want > room) {
    f = (room > 0.0) ? room / want : 0.0;
  }
  return f;
}

// A requested size scaled by heap_as_scale, in whole multiples of 2^20 cells, at least `floor`.
static u64 heap_as_fit(u64 cells, u64 floor) {
  double f = heap_as_scale();
  if (f >= 1.0 || cells == 0) {
    return cells;
  }
  u64 c = ((u64)((double)cells * f)) & ~((1ULL << 20) - 1u);
  return (c < floor) ? floor : c;
}

fn u64 thvm_heap_cells(void) {
#ifdef THVM_TPTP_EMBEDDED
  if (g_embedded_heap_cells != 0) {
    return g_embedded_heap_cells;
  }
#endif
  return heap_as_fit(heap_cells_req(), 1ULL << 20);
}

fn u64 thvm_heap_perm_cells(void) {
#ifdef THVM_TPTP_EMBEDDED
  if (g_embedded_heap_cells != 0) {
    return 0;
  }
#endif
  return heap_as_fit(perm_cells_req(), 1ULL << 20);
}

fn u64 thvm_heap_map_cells(void) {
  return thvm_heap_cells() + thvm_heap_perm_cells();
}

// Bump-allocate n permanent cells; 0 when the tail is absent or full
// (a real loc is never 0: the tail starts past both semi-spaces).
fn u64 heap_perm_alloc(u64 n) {
#ifdef THVM_TPTP_EMBEDDED
  if (g_embedded_lane_gc) {
    if (n == 0 || HEAP_PERM_USED + n > g_lane_perm_cells) return 0;
    u64 loc = g_lane_perm_lo + HEAP_PERM_USED;
    HEAP_PERM_USED += n;
    return loc;
  }
#endif
  if (n == 0 || HEAP_PERM_USED + n > thvm_heap_perm_cells()) return 0;
  u64 loc = thvm_heap_cells() + HEAP_PERM_USED;
  HEAP_PERM_USED += n;
  return loc;
}

// Hands the tail out from its start again, once nothing reads what it holds:
// a run's proof-only trace is dead when the next run reclaims its heap.
fn void heap_perm_reset(void) { HEAP_PERM_USED = 0; }


fn void gc_reset(void) {
  GC_ENABLED    = 0;
  GC_SPACE_SZ   = 0;
  GC_FROM_START = 0;
  GC_FROM_END   = 0;
  GC_TO_START   = 0;
  GC_TO_END     = 0;
  GC_COUNT      = 0;
}

// First allocatable cell of a semi-space.  Loc 0 reads as "none" (an unbound
// book binder, assign_fire_claim, heap_perm_alloc), so no node lives there.
static u64 gc_space_base(u64 start) {
  return start == 0 ? 1 : start;
}

fn void gc_init(u64 space_words) {
  if (2 * space_words > thvm_heap_cells()) {
    fprintf(stderr, "gc_init: %llu cells x 2 exceeds heap=%llu\n",
            (unsigned long long)space_words,
            (unsigned long long)thvm_heap_cells());
    exit(1);
  }
  GC_ENABLED    = 1;
  GC_SPACE_SZ   = space_words;
  GC_FROM_START = 0;
  GC_FROM_END   = space_words;
  GC_TO_START   = space_words;
  GC_TO_END     = 2 * space_words;
  GC_COUNT      = 0;
  HEAP_PERM_USED = 0;
  HEAP_NEXT = gc_space_base(GC_FROM_START);
}

fn u64 gc_count(void)        { return GC_COUNT; }
fn int gc_enabled(void) {
#ifdef THVM_TPTP_EMBEDDED
  if (g_embedded_heap_cells != 0) {
    return g_embedded_lane_gc;
  }
#endif
  return GC_ENABLED;
}

#ifdef THVM_TPTP_EMBEDDED
// A lane's permanent tail (perm_lo, the first cell past its semi-spaces) and
// the kernel heap's collector state, kept while the lane collects.
typedef struct {
  u64 perm_lo;
  int enabled;
  u64 space, from_start, from_end, to_start, to_end, count, perm_used;
} GcLane;

// The cells [lo, hi) of the embedded heap become two semi-spaces that the
// completion engine collects (thvm_atp_gc_collect) for one lane, so a lane
// runs as long as its live set fits instead of until its allocations fill
// the heap.  An eighth of the region on top is the lane's permanent tail
// (heap_perm_alloc), where the proof-only trace goes as under FindProof
// --proof.  The cells below lo hold what the solver built before the lane
// and never move.  The collection moves the roots it is given alone: the
// runtime's side tables name the kernel's heap, not this one.  0 (nothing
// changed) when the region is too small to split.
fn int gc_embedded_lane_begin(u64 lo, u64 hi, GcLane *saved) {
  if (g_embedded_heap_cells == 0 || g_embedded_lane_gc || hi <= lo ||
      (hi - lo) / 4 < 4 * GC_MARGIN) {
    return 0;
  }
  u64 perm      = (hi - lo) / 8;
  u64 space     = (hi - lo - perm) / 2;
  *saved = (GcLane){lo + 2 * space, GC_ENABLED, GC_SPACE_SZ, GC_FROM_START,
                    GC_FROM_END, GC_TO_START, GC_TO_END, GC_COUNT, HEAP_PERM_USED};
  g_lane_perm_lo    = saved->perm_lo;
  g_lane_perm_cells = hi - g_lane_perm_lo;
  HEAP_PERM_USED    = 0;
  GC_ENABLED    = 1;
  GC_SPACE_SZ   = space;
  GC_FROM_START = lo;
  GC_FROM_END   = lo + space;
  GC_TO_START   = lo + space;
  GC_TO_END     = lo + 2 * space;
  g_embedded_lane_gc = 1;
  return 1;
}

// Back to the kernel heap's collector state; the caller rewinds HEAP_NEXT.
fn void gc_embedded_lane_end(const GcLane *saved) {
  g_embedded_lane_gc = 0;
  GC_ENABLED    = saved->enabled;
  GC_SPACE_SZ   = saved->space;
  GC_FROM_START = saved->from_start;
  GC_FROM_END   = saved->from_end;
  GC_TO_START   = saved->to_start;
  GC_TO_END     = saved->to_end;
  GC_COUNT      = saved->count;
  HEAP_PERM_USED = saved->perm_used;
}
#endif
fn u64 gc_from_start(void)   { return GC_FROM_START; }
fn u64 gc_from_end(void)     { return GC_FROM_END; }

// The host's heap_end() inside an ahead-of-time module (src/aot/worker.c),
// whose collector state is its own and stays unset; 0 elsewhere.
static u64 HEAP_HOST_END = 0;

fn void heap_host_end_set(u64 end) { HEAP_HOST_END = end; }

// First cell past the ones an allocation may take.
fn u64 heap_end(void) {
  if (gc_enabled()) {
    return gc_from_end();
  }
  return HEAP_HOST_END != 0 ? HEAP_HOST_END : thvm_heap_cells();
}
fn u64 gc_live_start(void)   { return gc_enabled() ? gc_space_base(GC_FROM_START) : 0; }

// States of the unforced ALOs this collection moves: their chain entries name
// dyn LAM cells (ALO_STATES) and dup cells (DUP_SHARE) that must move too.
static u32 *GC_ALO_WORK     = NULL;
static u32  GC_ALO_WORK_LEN = 0;
static u32  GC_ALO_WORK_CAP = 0;

static void gc_alo_note(u32 state) {
  if (GC_ALO_WORK_LEN == GC_ALO_WORK_CAP) {
    u32  cap = GC_ALO_WORK_CAP ? 2 * GC_ALO_WORK_CAP : 1024;
    u32 *w   = (u32 *)realloc(GC_ALO_WORK, (size_t)cap * sizeof *w);
    if (w == NULL) thvm_fatal("gc: out of memory for the ALO state worklist");
    GC_ALO_WORK     = w;
    GC_ALO_WORK_CAP = cap;
  }
  GC_ALO_WORK[GC_ALO_WORK_LEN++] = state;
}

// The depth-first walk's frames: moved nodes whose cells [i, size) still name
// from-space.  They live here, not on the C stack, which a 100,000-deep term
// would overflow.
typedef struct {
  u64 dst;
  u32 i;
  u32 size;
} GcFrame;

static GcFrame *GC_STACK     = NULL;
static u32      GC_STACK_LEN = 0;
static u32      GC_STACK_CAP = 0;

// Cells below `first` move as they are; gc_evacuate moves what the rest name.
static u64 gc_evacuate_cells(u64 loc, u32 size, u32 first, u64 *alloc) {
  u64 dst = *alloc;
  *alloc += size;
  for (u32 i = 0; i < size; i++) {
    HEAP[dst + i] = HEAP[loc + i];
  }
  HEAP[loc] = term_new(0, GC_FWD_TAG, 0, dst);
  if (first < size) {
    if (GC_STACK_LEN == GC_STACK_CAP) {
      u32      cap = GC_STACK_CAP ? 2 * GC_STACK_CAP : 1024;
      GcFrame *stk = (GcFrame *)realloc(GC_STACK, (size_t)cap * sizeof *stk);
      if (stk == NULL) {
        thvm_fatal("gc: out of memory for the evacuation stack");
      }
      GC_STACK     = stk;
      GC_STACK_CAP = cap;
    }
    GC_STACK[GC_STACK_LEN++] = (GcFrame){ dst, first, size };
  }
  return dst;
}

// Moves t's node alone; gc_evacuate's loop moves what its cells name.
static Term gc_move(Term t, u64 *alloc) {
  if (t == 0) return 0;
  u8  tag = term_tag(t);
  u64 loc = term_val(t);

  if (tag == TAG_NUM || tag == TAG_TEN || tag == TAG_REF ||
      tag == TAG_ERA || tag == TAG_ANY || tag == TAG_FVR ||
      tag == GC_FWD_TAG) {
    return t;
  }
  // A 0-arg PRI (val 0) owns no cells.
  if (tag == TAG_PRI && loc == 0) return t;

  // Permanent-tail and to-space locs never move.
  if (loc < GC_FROM_START || loc >= GC_FROM_END) return t;

  Term cell0 = HEAP[loc];
  if (term_tag(cell0) == GC_FWD_TAG) {
    u64 new_loc = term_val(cell0);
    return term_new(term_sub_get(t), tag, term_ext(t), new_loc);
  }

  u32 size = term_cells(t, HEAP);
  if (size == 0) return t;

  // An unforced ALO's cell 0 is a book term, its NUM state in cell 1; alo_force
  // leaves the dyn result and an ERA.
  u32 first = (tag == TAG_ALO && term_tag(HEAP[loc + 1]) == TAG_NUM) ? 1 : 0;
  if (first) gc_alo_note((u32)term_val(HEAP[loc + 1]));
  u64 new_loc = gc_evacuate_cells(loc, size, first, alloc);
  return term_new(term_sub_get(t), tag, term_ext(t), new_loc);
}

// Moves t and everything it reaches, depth first: a node's cells in order,
// each one's whole subterm before the next, as a recursive walk would.
static Term gc_evacuate(Term t, u64 *alloc) {
  u32  base = GC_STACK_LEN;
  Term r    = gc_move(t, alloc);
  while (GC_STACK_LEN > base) {
    GcFrame *f = &GC_STACK[GC_STACK_LEN - 1];
    if (f->i == f->size) {
      GC_STACK_LEN--;
      continue;
    }
    u64 at = f->dst + f->i++;
    HEAP[at] = gc_move(HEAP[at], alloc);
  }
  return r;
}

// Keep and re-point what the live ALO states name: each chain entry's LAM cell
// and the dup cell DUP_SHARE holds for a live state (state 0 included, the REF
// unfold's).  Moving a cell can reach more unforced ALOs, so this runs until no
// state turns live and no entry moves.
static void gc_evacuate_alo_states(u64 *alloc) {
  if (GC_ALO_WORK_LEN == 0) return;
  u32 n    = ALO_STATES_NEXT > 0 ? ALO_STATES_NEXT : 1;
  u8 *live = (u8 *)calloc(n, 1);
  if (live == NULL) thvm_fatal("gc: out of memory for the ALO state marks");
  for (;;) {
    while (GC_ALO_WORK_LEN > 0) {
      u32 st = GC_ALO_WORK[--GC_ALO_WORK_LEN];
      if (st >= n || live[st]) continue;
      live[st] = 1;
      if (st != 0) {
        Term v = gc_evacuate(term_new(0, TAG_VAR, 0, ALO_STATES[st].new_loc), alloc);
        ALO_STATES[st].new_loc = term_val(v);
        gc_alo_note(ALO_STATES[st].parent);
      }
    }
    u32 moved = 0;
    for (u32 i = 0; i < DUP_SHARE_SLOTS; i++) {
      DupShareEntry *e = &DUP_SHARE[i];
      if (e->gen != DUP_SHARE_GEN || e->state_id >= n || !live[e->state_id]) continue;
      Term v = gc_evacuate(term_new(0, TAG_VAR, 0, e->dyn_loc), alloc);
      if (term_val(v) != e->dyn_loc) {
        e->dyn_loc = term_val(v);
        moved++;
      }
    }
    if (GC_ALO_WORK_LEN == 0 && moved == 0) break;
  }
  free(live);
}

// Re-key the lam-shape table through the forward pointers, before the swap.
// Book keys, other contexts' keys (LAM_SHAPE_CTX_MASK) and locs outside
// from-space keep their entries; a current-context LAM that died loses its.
static void gc_remap_lam_shape(void) {
  u32 cap = LAM_SHAPE_CAP;
  u64 cur_ctx = ((u64)thvm_context_current() & 0xF) << LAM_SHAPE_CTX_SHIFT;
  typedef struct { u64 key; Shape shape; } Pair;
  Pair *snap = (Pair *)malloc(sizeof(Pair) * cap);
  if (!snap) return;
  u32 n_snap = 0;
  for (u32 i = 0; i < cap; i++) {
    if (LAM_SHAPE_TABLE[i].occupied) {
      snap[n_snap].key   = LAM_SHAPE_TABLE[i].key;
      snap[n_snap].shape = LAM_SHAPE_TABLE[i].shape;
      n_snap++;
    }
  }
  lam_shape_reset();
  for (u32 i = 0; i < n_snap; i++) {
    u64 key = snap[i].key;
    if (key & LAM_SHAPE_BOOK_BIT) {
      lam_shape_set_keyed(key, &snap[i].shape);
      continue;
    }
    if ((key & LAM_SHAPE_CTX_MASK) != cur_ctx) {
      lam_shape_set_keyed(key, &snap[i].shape);
      continue;
    }
    u64 loc = key & ~LAM_SHAPE_CTX_MASK;
    if (loc < GC_FROM_START || loc >= GC_FROM_END) {
      lam_shape_set_keyed(key, &snap[i].shape);
      continue;
    }
    Term cell = HEAP[loc];
    if (term_tag(cell) == GC_FWD_TAG) {
      lam_shape_set_keyed(term_val(cell) | cur_ctx, &snap[i].shape);
    }
  }
  free(snap);
}

static void gc_evacuate_side_tables(u64 *alloc) {
  for (u32 i = 0; i < EXTERN_PINNED_TERMS_LEN; i++) {
    EXTERN_PINNED_TERMS[i] = gc_evacuate(EXTERN_PINNED_TERMS[i], alloc);
  }
  if (EXTERN_PIN_HANDLES != NULL) {
    for (u64 i = 0; i < EXTERN_PIN_HANDLE_CAP; i++) {
      if (EXTERN_PIN_HANDLES[i] != 0) {
        EXTERN_PIN_HANDLES[i] = gc_evacuate(EXTERN_PIN_HANDLES[i], alloc);
      }
    }
  }
  // WNF_LAST_STACK: the frames a step-limited wnf_n left pending.
  for (u32 i = 0; i < WNF_LAST_STACK_LEN; i++) {
    WNF_LAST_STACK[i] = gc_evacuate(WNF_LAST_STACK[i], alloc);
  }
  // The index simplifier's certificate (uop/cert.c), read after the realizes it spans.
  for (u32 i = 0; i < uop_cert_len; i++) {
    Term *f[4] = {&uop_cert_steps[i].a, &uop_cert_steps[i].b, &uop_cert_steps[i].c, &uop_cert_steps[i].result};
    for (u32 j = 0; j < 4; j++) {
      if (*f[j] != 0) {
        *f[j] = gc_evacuate(*f[j], alloc);
      }
    }
  }
  // TenDesc.grad: a leaf's lazy gradient, read or summed onto after this realize.
  for (u32 t = 0; t < TENS_NEXT; t++) {
    if (TENS[t].grad != 0) {
      TENS[t].grad = gc_evacuate(TENS[t].grad, alloc);
    }
  }
  // KernelEntry Terms (output_tid and input_tids[] are TenDesc ids).  The
  // renderer names buffers by Term identity, so the lifted buffers move too.
  for (u32 k = 0; k < KERNELS_NEXT; k++) {
    KernelEntry *ke = &KERNELS[k];
    if (ke->source_uop != 0) {
      ke->source_uop = gc_evacuate(ke->source_uop, alloc);
    }
    if (ke->compute_bufferize != 0) {
      ke->compute_bufferize = gc_evacuate(ke->compute_bufferize, alloc);
    }
    if (ke->post_write != 0) {
      ke->post_write = gc_evacuate(ke->post_write, alloc);
    }
    if (ke->cached_lift.store_root != 0) {
      ke->cached_lift.store_root =
          gc_evacuate(ke->cached_lift.store_root, alloc);
    }
    if (ke->cached_lift_init_root != 0) {
      ke->cached_lift_init_root =
          gc_evacuate(ke->cached_lift_init_root, alloc);
    }
    if (ke->cached_lift.out_buf != 0) {
      ke->cached_lift.out_buf =
          gc_evacuate(ke->cached_lift.out_buf, alloc);
    }
    if (ke->cached_lift.in_bufs != NULL) {
      for (u32 i = 0; i < ke->cached_lift.n_inputs; i++) {
        if (ke->cached_lift.in_bufs[i] != 0) {
          ke->cached_lift.in_bufs[i] =
              gc_evacuate(ke->cached_lift.in_bufs[i], alloc);
        }
      }
    }
    if (ke->input_terms != NULL) {
      for (u32 i = 0; i < ke->n_inputs; i++) {
        if (ke->input_terms[i] != 0) {
          ke->input_terms[i] = gc_evacuate(ke->input_terms[i], alloc);
        }
      }
    }
  }
  // The STAGEs the open realize lowered (materialize_stage).
  for (u32 i = 0; i < STAGE_DONE_LEN; i++) {
    STAGE_DONE_FROM[i] = gc_evacuate(STAGE_DONE_FROM[i], alloc);
  }
}

// Where a from-space node's base cell lives after evacuation; ~0 when the
// node died.  A loc outside from-space does not move.
fn u64 gc_forward_loc(u64 loc) {
  if (loc < GC_FROM_START || loc >= GC_FROM_END) {
    return loc;
  }
  Term c = HEAP[loc];
  return term_tag(c) == GC_FWD_TAG ? term_val(c) : ~0ull;
}

// Evacuates `roots` in place; HEAP_NEXT ends just past the live cells.
fn void gc_collect(Term *roots, u32 n_roots) {
  if (!gc_enabled()) return;

  GC_COUNT++;
  GC_ALO_WORK_LEN = 0;
  wnf_stuck_drop();
  u64 alloc = gc_space_base(GC_TO_START);
#ifdef THVM_TPTP_EMBEDDED
  if (g_embedded_lane_gc) {
    for (u32 i = 0; i < n_roots; i++) {
      if (roots[i] != 0) roots[i] = gc_evacuate(roots[i], &alloc);
    }
    u64 swap_start = GC_FROM_START, swap_end = GC_FROM_END;
    GC_FROM_START = GC_TO_START;
    GC_FROM_END   = GC_TO_END;
    GC_TO_START   = swap_start;
    GC_TO_END     = swap_end;
    HEAP_NEXT = alloc;
    return;
  }
#endif
  materialized_loc_gc_before();

  for (u32 i = 0; i < n_roots; i++) {
    if (roots[i] != 0) roots[i] = gc_evacuate(roots[i], &alloc);
  }

  gc_evacuate_side_tables(&alloc);
  gc_evacuate_alo_states(&alloc);

  // After every evacuation and before the swap: its keys are from-space locs.
  gc_remap_lam_shape();

  // The hash-cons caches would return dangling Terms; they refill on demand.
  uop_const_cache_reset();
  uop_mov_cache_reset();
  // A stale loc would name an unrelated cell: the loc -> tid cache re-keys
  // through the forward pointers, the loc-keyed upload caches are cleared.
  materialized_loc_gc_after();
  copy_upload_cache_reset();
  weight_move_cache_reset();
  kernel_input_upload_reset();

  u64 swap_start = GC_FROM_START, swap_end = GC_FROM_END;
  GC_FROM_START = GC_TO_START;
  GC_FROM_END   = GC_TO_END;
  GC_TO_START   = swap_start;
  GC_TO_END     = swap_end;
  HEAP_NEXT = alloc;
}

// One collection that ends in the low semi-space, copying back when the swap
// left the live cells in the high one.  The scheduler's loc-indexed scratch
// arrays span HEAP_NEXT (materialize.c, bufferize_classify.c), so a realize
// costs memory in proportion to live work only while the live cells sit at the
// bottom of the heap: from the high space each array is the size of a whole
// semi-space.
fn void gc_collect_low(Term *roots, u32 n_roots) {
  if (!gc_enabled()) return;
  gc_collect(roots, n_roots);
  if (GC_FROM_START != 0) {
    gc_collect(roots, n_roots);
    GC_COUNT--;
  }
}

