// schedule/materialize.c - the scheduler: a realize root's UOp graph to
// kernels.
//
// bufferize_classify (which runs the unified rangeify pass) picks the realize
// boundaries; topo_sort_boundaries puts them in fire order in BOUNDARY_ORDER;
// emit_kernel_for_boundary emits a KernelEntry per boundary, whose inputs are
// the tensors its store root reads (kernel_bind_inputs).  A root that holds an
// unsupported op or leaf (kernel_ast_is_bound) gets no kernel, and
// thvm_materialize then rewinds and returns its input unchanged.  The per-pass
// memory planners and the cross-pass and cross-realize caches live here too.

// Recursion budget of the graph walks and rewrites below.  Past it a walk
// returns a wrong result (the term unchanged, 0 or an empty set) instead of
// failing, so it must exceed the depth of any graph that gets fused.
#define MAT_MAX_WALK_DEPTH 65536u

// Defined in jit/capture.c, which the unity build includes after this file.
// The movement-root gather asks whether a capture is recording and records a
// replayable JIT_OP_GATHER, so a replay re-runs the host gather off the live
// source.
fn int  jit_is_capturing(void);
fn void jit_capture_record_gather(u32 src_tid, u32 dst_buf);
// The capture-recycle pool (jit/capture.c, Metal only): push parks a dead
// captured intermediate for same-size reuse, pop adopts one for a captured
// kernel output, drain forgets the survivors at each pass end, as
// mem_plan_drain does for the freelist.  Outside a capture all three
// do nothing.
fn int  jit_caprecycle_push(Backend *b, u32 buf_id);
fn u32  jit_caprecycle_pop(Backend *b, u64 nbytes);
fn void jit_caprecycle_drain(void);

#define BOUNDARY_ORDER_CAP 16384
static u64  BOUNDARY_ORDER[BOUNDARY_ORDER_CAP];
static u32  BOUNDARY_TID  [BOUNDARY_ORDER_CAP];   // emitted output TenDesc id
static Term BOUNDARY_TERM [BOUNDARY_ORDER_CAP];   // emitted UOP_KERNEL term

// Per boundary, the UOP_BUFFERIZE the rangeify pass emitted there
// (rangeify_unified_bufferize_at), tinygrad's STAGE (schedule/indexing.py:92).
// Set by topo_sort_boundaries; boundary_index_for_bufferize finds the stage a
// kernel reads in it.
static Term BOUNDARY_BUFFERIZE_TERM[BOUNDARY_ORDER_CAP];
static u32  BOUNDARY_ORDER_LEN = 0;

// fp8-cast transients (BUFFERIZE_REASON_FP8_TRANSIENT): the bf16 weight a
// force-realized fp8 -> bf16 cast produces, read only by the matmul reduce that
// forced it.  Recorded at emit and freed at the end of the realize
// (thvm_free_fp8_transients); otherwise mark_heap_rooted_preserve's raw heap
// scan finds the kloc+0 TAG_TEN cell and keeps the buffer across realizes.
#define FP8_TRANSIENT_CAP 4096
static u32 FP8_TRANSIENT_TIDS [FP8_TRANSIENT_CAP];
static u64 FP8_TRANSIENT_KLOCS[FP8_TRANSIENT_CAP];  // kloc+0 holds TAG_TEN(tid)
static u64 FP8_TRANSIENT_PINS [FP8_TRANSIENT_CAP];  // kernel-term pin cell
static u32 FP8_TRANSIENT_LEN = 0;

// Open-addressed loc -> BOUNDARY_ORDER index hash behind
// boundary_index_for_loc.
#define BOUNDARY_HASH_CAP   (1u << 16)        // 4x BOUNDARY_ORDER_CAP
#define BOUNDARY_HASH_EMPTY 0xFFFFFFFFu
static u32 BOUNDARY_HASH[BOUNDARY_HASH_CAP];

static inline u32 boundary_hash_of(u64 loc) {
  loc ^= loc >> 33; loc *= 0xff51afd7ed558ccdULL;
  loc ^= loc >> 33; loc *= 0xc4ceb9fe1a85ec53ULL;
  loc ^= loc >> 33;
  return (u32)loc & (BOUNDARY_HASH_CAP - 1);
}

static void boundary_hash_clear(void) {
  for (u32 i = 0; i < BOUNDARY_HASH_CAP; i++) BOUNDARY_HASH[i] = BOUNDARY_HASH_EMPTY;
}

static void boundary_hash_insert(u64 loc, u32 idx) {
  u32 h = boundary_hash_of(loc);
  for (u32 probe = 0; probe < BOUNDARY_HASH_CAP; probe++) {
    u32 i = (h + probe) & (BOUNDARY_HASH_CAP - 1);
    if (BOUNDARY_HASH[i] == BOUNDARY_HASH_EMPTY) {
      BOUNDARY_HASH[i] = idx;
      return;
    }
  }
}

// Open-addressed BUFFERIZE Term -> BOUNDARY_ORDER index hash for
// kernel_bind_read, filled by topo_sort_boundaries.
static u32 BOUNDARY_BUF_HASH[BOUNDARY_HASH_CAP];

static inline u32 boundary_term_hash_of(Term t) {
  u64 v = (u64)t;
  v ^= v >> 33; v *= 0xff51afd7ed558ccdULL;
  v ^= v >> 33; v *= 0xc4ceb9fe1a85ec53ULL;
  v ^= v >> 33;
  return (u32)v & (BOUNDARY_HASH_CAP - 1);
}

static void boundary_buf_hash_clear(void) {
  for (u32 i = 0; i < BOUNDARY_HASH_CAP; i++) {
    BOUNDARY_BUF_HASH[i] = BOUNDARY_HASH_EMPTY;
  }
}

// Each BUFFERIZE keeps the first idx inserted.
static void boundary_buf_hash_insert(Term buf, u32 idx) {
  u32 h = boundary_term_hash_of(buf);
  for (u32 probe = 0; probe < BOUNDARY_HASH_CAP; probe++) {
    u32 i = (h + probe) & (BOUNDARY_HASH_CAP - 1);
    if (BOUNDARY_BUF_HASH[i] == BOUNDARY_HASH_EMPTY) {
      BOUNDARY_BUF_HASH[i] = idx;
      return;
    }
    if (BOUNDARY_BUFFERIZE_TERM[BOUNDARY_BUF_HASH[i]] == buf) {
      return;
    }
  }
}

// The BOUNDARY_ORDER index of the boundary whose BUFFERIZE is buf, or
// 0xFFFFFFFF.
static u32 boundary_index_for_bufferize(Term buf) {
  u32 h = boundary_term_hash_of(buf);
  for (u32 probe = 0; probe < BOUNDARY_HASH_CAP; probe++) {
    u32 idx = BOUNDARY_BUF_HASH[(h + probe) & (BOUNDARY_HASH_CAP - 1)];
    if (idx == BOUNDARY_HASH_EMPTY) {
      return 0xFFFFFFFFu;
    }
    if (idx < BOUNDARY_ORDER_LEN && BOUNDARY_BUFFERIZE_TERM[idx] == buf) {
      return idx;
    }
  }
  return 0xFFFFFFFFu;
}

// loc -> tid cache: once emit_kernel_for_boundary realizes the UOp at heap loc
// into TENS[tid], a later sub-pass of the realize (or a later realize in a JIT
// span) that reaches loc substitutes TAG_TEN(tid) instead of re-emitting.
// tinygrad rewrites each live Tensor's realized UOp to its storage instead
// (tensor.py:204-208).  Cleared at each realize's start and end (realize.c),
// re-keyed across a heap collection (materialized_loc_gc_after).
#define MATERIALIZED_LOC_CAP    (1u << 17)
#define MATERIALIZED_LOC_EMPTY  0
typedef struct {
  u64 loc;
  u32 tid;
  u32 op;    // the opcode of the node at loc
} MaterializedLocEntry;
static MaterializedLocEntry MATERIALIZED_LOC_TABLE[MATERIALIZED_LOC_CAP];
static u32                  MATERIALIZED_LOC_LEN = 0;

// The realize fixpoint counts as progress each write whose dst or src a pass
// resolved in place: the write fires in the next pass, which may emit no
// kernel.
static u64 MATERIALIZE_WRITES_RESOLVED = 0;

// Cross-sub-pass shared buffers.  A TAG_CTR bundle materializes one child per
// thvm_materialize sub-pass.  A boundary two or more roots reach
// (xpass_is_shared) is cached by the first sub-pass and recorded there with
// MEM_PLAN_LAST_USE_NEVER, so that pass never recycles bytes a sibling still
// reads; the last consuming sub-pass frees it after its last reader
// (xpass_shared_input_plan), as tinygrad frees after a buffer's last appearance
// in the whole schedule (schedule/memory.py:28-32, 44).  This table holds those
// tids until materialized_loc_clear wipes the cache: last_root is 1 + the
// highest CTR child index reaching the boundary (only that root's pass frees
// it), loc is the boundary loc.
#define XPASS_SHARED_TID_CAP  4096
typedef struct { u32 tid; u32 last_root; u64 loc; } XPassSharedTid;
static XPassSharedTid XPASS_SHARED_TIDS[XPASS_SHARED_TID_CAP];
static u32 XPASS_SHARED_TID_LEN = 0;

static void xpass_shared_tid_add(u32 tid, u32 last_root, u64 loc) {
  if (tid == 0 || XPASS_SHARED_TID_LEN >= XPASS_SHARED_TID_CAP) return;
  for (u32 i = 0; i < XPASS_SHARED_TID_LEN; i++)
    if (XPASS_SHARED_TIDS[i].tid == tid) return;
  XPASS_SHARED_TIDS[XPASS_SHARED_TID_LEN].tid       = tid;
  XPASS_SHARED_TIDS[XPASS_SHARED_TID_LEN].last_root = last_root;
  XPASS_SHARED_TIDS[XPASS_SHARED_TID_LEN].loc       = loc;
  XPASS_SHARED_TID_LEN++;
}

static void xpass_shared_tid_reset(void) { XPASS_SHARED_TID_LEN = 0; }

// Heap-rewrite journal.  materialize_subst_cached_rec overwrites cells of the
// shared hash-consed heap with TAG_TEN leaves, but the cache behind them lasts
// one realize, after which the leaves would name tids whose buffers the
// rollback reclaimed.  Every rewrite is journaled and undone when the cache is
// cleared; only UOp-produced intermediates are substituted, so undoing all of
// them is exact.
#define SUBST_JOURNAL_CAP  (1u << 16)
typedef struct {
  u64  cell;     // heap cell that was overwritten (loc + child index)
  Term orig;     // original child term to restore
} SubstJournalEntry;
static SubstJournalEntry SUBST_JOURNAL[SUBST_JOURNAL_CAP];
static u32               SUBST_JOURNAL_LEN = 0;

// Journal a heap rewrite for materialized_loc_clear to undo.  0 when the
// journal is full: the caller must then not rewrite the cell.
static int subst_journal_record(u64 cell, Term orig) {
  if (SUBST_JOURNAL_LEN >= SUBST_JOURNAL_CAP) return 0;
  SUBST_JOURNAL[SUBST_JOURNAL_LEN].cell = cell;
  SUBST_JOURNAL[SUBST_JOURNAL_LEN].orig = orig;
  SUBST_JOURNAL_LEN++;
  return 1;
}

static void subst_journal_restore(void) {
  // Newest first, so a cell rewritten twice ends at its first original.
  for (u32 i = SUBST_JOURNAL_LEN; i > 0; i--) {
    heap_set(SUBST_JOURNAL[i - 1].cell, SUBST_JOURNAL[i - 1].orig);
  }
  SUBST_JOURNAL_LEN = 0;
}

// Cross-pass consumer count.  bufferize_classify runs per subgraph (a CTR
// child, an ASSIGN src), so a forward activation that two sibling subgraphs
// read looks single-use to the first, whose planner would recycle it while a
// later sibling reads the cached tid.  tinygrad plans over one linear schedule
// of the whole step (schedule/memory.py:28-32).  XPASS_CC counts the distinct
// top-level roots that reach each UOp loc (a fresh bitmap per root), and
// arena_compute keeps a shared boundary's slot until its pass ends.
#define XPASS_CC_CAP   (1u << 17)        // open-addressed by loc
//   count      top-level roots that reach loc; 2 or more = shared
//   last_root  1 + the highest CTR child index that reaches loc (0 = unset),
//              the last consuming sub-pass
//   held       a realize root, or a buffer a root's movement chain views: the
//              caller gets it back, so no planner recycles it (tinygrad's
//              held_bufs: schedule/memory.py:12-13, schedule/__init__.py:303).
//              A root another root reads has an in-pass consumer, which the
//              last_use == 0 sink test misses.
//   parent     the first UOp seen reading loc, over every root (XPASS_ROOT for
//              a top-level root)
//   nparent    the distinct UOps that read loc over every root, each root that is
//              loc itself counting as one
typedef struct { u64 loc; u64 parent; u32 count; u32 last_root; u32 nparent; u8 held; } XPassCCEntry;
static XPassCCEntry XPASS_CC[XPASS_CC_CAP];
static u32          XPASS_CC_LEN    = 0;
static u8           XPASS_CC_ACTIVE = 0;  // 1 once a realize populated it
static u8           XPASS_CC_FULL   = 0;  // 1 once a loc went uncounted
#define XPASS_ROOT  (~(u64)0)

static inline u32 xpass_cc_hash(u64 loc) {
  loc ^= loc >> 33; loc *= 0xff51afd7ed558ccdULL;
  loc ^= loc >> 33; loc *= 0xc4ceb9fe1a85ec53ULL;
  loc ^= loc >> 33;
  return (u32)loc & (XPASS_CC_CAP - 1);
}

// Count one more root reaching loc (the caller's per-root bitmap dedups within
// a root) and raise its last_root to root_idx + 1.
static void xpass_cc_bump(u64 loc, u32 root_idx) {
  if (XPASS_CC_LEN * 2 > XPASS_CC_CAP) {   // past half full: stop counting
    XPASS_CC_FULL = 1;
    return;
  }
  u32 h = xpass_cc_hash(loc);
  u32 rr = root_idx + 1;
  for (u32 probe = 0; probe < XPASS_CC_CAP; probe++) {
    u32 i = (h + probe) & (XPASS_CC_CAP - 1);
    if (XPASS_CC[i].loc == 0 && XPASS_CC[i].count == 0) {
      XPASS_CC[i].loc = loc; XPASS_CC[i].count = 1;
      XPASS_CC[i].last_root = rr; XPASS_CC_LEN++; return;
    }
    if (XPASS_CC[i].loc == loc) {
      XPASS_CC[i].count++;
      if (rr > XPASS_CC[i].last_root) XPASS_CC[i].last_root = rr;
      return;
    }
  }
}

static XPassCCEntry *xpass_cc_slot(u64 loc) {
  u32 h = xpass_cc_hash(loc);
  for (u32 probe = 0; probe < XPASS_CC_CAP; probe++) {
    u32 i = (h + probe) & (XPASS_CC_CAP - 1);
    if (XPASS_CC[i].loc == 0 && XPASS_CC[i].count == 0) return NULL;
    if (XPASS_CC[i].loc == loc) return &XPASS_CC[i];
  }
  return NULL;
}

static XPassCCEntry *xpass_cc_find(u64 loc) {
  return XPASS_CC_ACTIVE ? xpass_cc_slot(loc) : NULL;
}

// Note that parent, not seen before, reads loc, once xpass_cc_bump made loc's
// entry.
static void xpass_cc_note_parent(u64 loc, u64 parent) {
  XPassCCEntry *e = xpass_cc_slot(loc);
  if (e == NULL) {
    XPASS_CC_FULL = 1;
  } else if (e->nparent++ == 0) {
    e->parent = parent;
  }
}

static u32 xpass_root_reach(u64 loc) {
  XPassCCEntry *e = xpass_cc_find(loc);
  return e ? e->count : 0;
}

static u32 xpass_last_root(u64 loc) {
  XPassCCEntry *e = xpass_cc_find(loc);
  return e ? e->last_root : 0;
}

// Reached by two or more roots: the producing sub-pass must not recycle it,
// since a sibling reads its cached tid.  xpass_shared_input_plan frees it in
// the consuming sub-pass.
static int xpass_is_shared(u64 loc) { return xpass_root_reach(loc) >= 2; }

static int xpass_is_held(u64 loc) {
  XPassCCEntry *e = xpass_cc_find(loc);
  return e ? e->held : 0;
}

// Whether parent is the one UOp that reads loc in any root: every root that
// reaches loc reaches it through parent.
static int xpass_only_parent(u64 loc, u64 parent) {
  XPassCCEntry *e = xpass_cc_find(loc);
  return e != NULL && !XPASS_CC_FULL && e->nparent == 1 && e->parent == parent;
}

fn u32 xpass_readers(u64 loc) {
  XPassCCEntry *e = xpass_cc_find(loc);
  return e != NULL && !XPASS_CC_FULL ? e->nparent : 0;
}

// Whether another root's subgraph reads loc: more UOps read it over every root
// than the `here` consumers the current one has.
fn int xpass_read_elsewhere(u64 loc, u32 here) {
  return xpass_readers(loc) > here;
}

// Follow SUB-bit VAR and DP indirections, and a grad DP0 to its DUP's cell,
// without term_resolve's alo_force: this walk runs before materialize, and
// forcing an ALO layer mutates the heap.  An unforced ALO ends the walk, a
// conservative miss that treats a loc shared behind it as unshared.
static Term xpass_resolve_nf(Term t) {
  for (int hops = 0; hops < 256; hops++) {
    u8 tag = term_tag(t);
    if (tag == TAG_VAR) {
      Term cell = heap_read(term_val(t));
      if (!term_sub_get(cell)) return t;
      t = term_sub_set(cell, 0);
      continue;
    }
    if (tag == TAG_DP0 || tag == TAG_DP1) {
      Term cell = heap_read(term_val(t));
      if (term_sub_get(cell)) { t = term_sub_set(cell, 0); continue; }
      if (tag == TAG_DP0 && (term_ext(t) & DUP_GRAD_FLAG)) {
        t = heap_read(term_val(t)); continue;
      }
      return t;
    }
    return t;
  }
  return t;
}

// The first UOp under the structural wrappers the grad chain rule introduces
// (DP0/DP1, LAM, DUP, APP, SUP, OP2, MAT), resolved without forcing ALO layers;
// 0 for none or a UOP_KERNEL.
static Term xpass_resolve_uop(Term t, int depth) {
  if (depth > 64) return 0;
  t = xpass_resolve_nf(t);
  u8 tag = term_tag(t);
  if (tag == TAG_UOP) return (term_ext(t) == UOP_KERNEL) ? 0 : t;
  u32 ar = 0;
  switch (tag) {
    case TAG_DP0: case TAG_DP1: case TAG_LAM: case TAG_DUP: ar = 1; break;
    case TAG_APP: case TAG_SUP: case TAG_OP2: case TAG_MAT: ar = 2; break;
    default: return 0;
  }
  u64 loc = term_val(t);
  for (u32 i = 0; i < ar; i++) {
    Term u = xpass_resolve_uop(heap_read(loc + i), depth + 1);
    if (u != 0) return u;
  }
  return 0;
}

// Walk one root's UOp DAG, counting each loc it reaches once and noting the
// parents that read it.  `fresh` is 1 iff no earlier root reached `parent`, whose
// reads would otherwise count again.  visited is HEAP_NEXT long; the caller resets
// it per root.
static void xpass_cc_walk_rec(Term t, u8 *visited, u64 cap, u32 root_idx, u64 parent, int fresh) {
  if (term_tag(t) != TAG_UOP) {
    Term u = xpass_resolve_uop(t, 0);
    if (u == 0) return;
    t = u;
  }
  u32 op = term_ext(t);
  if (op == UOP_KERNEL) return;
  u64 loc = term_val(t);
  if (loc >= cap) return;
  int seen_here = visited[loc];
  int first     = !seen_here && xpass_cc_slot(loc) == NULL;
  if (!seen_here) {
    visited[loc] = 1;
    xpass_cc_bump(loc, root_idx);
  }
  if (fresh) {
    xpass_cc_note_parent(loc, parent);
  }
  if (seen_here) {
    return;
  }
  u8 ar = uop_arity((u8)op);
  u64 seen[MAX_UOP_SRC] = {0};
  u8  n_seen = 0;
  for (u8 i = 0; i < ar; i++) {
    Term child = xpass_resolve_uop(heap_read(loc + i), 0);
    if (child == 0) continue;
    u64 cloc = term_val(child);
    u8 dup = 0;
    for (u8 j = 0; j < n_seen; j++) if (seen[j] == cloc) { dup = 1; break; }
    if (dup) continue;
    seen[n_seen++] = cloc;
    xpass_cc_walk_rec(child, visited, cap, root_idx, loc, first);
  }
}

fn void xpass_cc_reset(void) {
  for (u32 i = 0; i < XPASS_CC_CAP; i++) {
    XPASS_CC[i].loc = 0; XPASS_CC[i].count = 0; XPASS_CC[i].last_root = 0;
    XPASS_CC[i].held = 0; XPASS_CC[i].parent = 0; XPASS_CC[i].nparent = 0;
  }
  XPASS_CC_LEN = 0;
  XPASS_CC_ACTIVE = 0;
  XPASS_CC_FULL = 0;
}

static u8 op_is_view_movement(u8 op);

// Mark a realize root's loc held, and each loc down its movement chain (a view
// root returns a view of that buffer).  The walk already counted these locs, so
// their entries exist.
static void xpass_cc_mark_held(Term root) {
  Term t = xpass_resolve_uop(root, 0);
  for (int hops = 0; t != 0 && hops < 256; hops++) {
    XPassCCEntry *e = xpass_cc_find(term_val(t));
    if (e == NULL) {
      return;
    }
    e->held = 1;
    if (!op_is_view_movement((u8)term_ext(t))) {
      return;
    }
    t = xpass_resolve_uop(heap_read(term_val(t)), 0);
  }
}

// Fill XPASS_CC from a realize root, one Term or a TAG_CTR bundle, with a fresh
// visited bitmap per top-level root so a loc two roots reach counts twice.
// realize.c calls it before each materialize of its fixpoint loop, as the
// backward graph can grow between iterations.
fn void xpass_cc_populate(Term root) {
  xpass_cc_reset();
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) return;
  if (term_tag(root) == TAG_CTR) {
    u32 n = term_ctr_n(root);
    for (u32 i = 0; i < n; i++) {
      memset(visited, 0, cap);
      xpass_cc_walk_rec(term_ctr_at(root, i), visited, cap, i, XPASS_ROOT, 1);
    }
  } else {
    xpass_cc_walk_rec(root, visited, cap, 0, XPASS_ROOT, 1);
  }
  free(visited);
  XPASS_CC_ACTIVE = 1;
  if (term_tag(root) == TAG_CTR) {
    u32 n = term_ctr_n(root);
    for (u32 i = 0; i < n; i++) {
      xpass_cc_mark_held(term_ctr_at(root, i));
    }
  } else {
    xpass_cc_mark_held(root);
  }
}

// The CTR child index being materialized (0 for a single root), set by
// thvm_materialize's CTR loop: xpass_shared_input_plan frees a shared
// boundary's buffer only in the pass of its last root (xpass_last_root - 1).
static u32 MATERIALIZE_CURRENT_ROOT = 0;

// Realize scope depth, entered and left by thvm_realize and thvm_realize_many.
// thvm_materialize consults the loc -> tid cache only inside a realize, so a
// test that calls it or bufferize_classify directly is never rewritten by
// entries an earlier test left behind.
static u32 MATERIALIZE_SCOPE_DEPTH = 0;
fn void materialized_loc_scope_enter(void) { MATERIALIZE_SCOPE_DEPTH++; }
fn void materialized_loc_scope_leave(void) {
  if (MATERIALIZE_SCOPE_DEPTH > 0) MATERIALIZE_SCOPE_DEPTH--;
}
fn u32  materialized_loc_scope_depth(void) { return MATERIALIZE_SCOPE_DEPTH; }

// JIT-capture realize-dedup span.  A captured training step realizes several
// times (loss, grads, optimizer step), and clearing the loc -> tid cache at
// each would re-emit and re-record the kernels they share, so inside the span
// the clear waits for materialized_loc_jit_span_end.  The capture pins every
// recorded output (buf_jit_pin), which the rollback skips, and
// materialized_loc_lookup misses on a dead buffer.  tinygrad realizes the step
// at once (`loss.realize(*opt.schedule_step())`).  A maxpool gradient's tie
// split (mixin/gradient.py:10-13) needs it: the pooled input, the forward MAX
// and the backward mask must read one buffer.  A value computed from a buffer
// that a realize of the span then writes leaves the cache with that realize, so
// a loss realized after the optimizer's step reads the new parameters, as it
// does outside a capture and in tinygrad.
static u32 MATERIALIZE_JIT_SPAN_DEPTH = 0;

// The buffers written since the last realize boundary of the span, as
// span_buf_key's keys.
static UOpMap SPAN_WRITES = {0};

static Term span_buf_key(Backend const *b, u32 buf_id) {
  return ((Term)(b->id + 1) << 32) | buf_id;
}

fn void materialized_loc_note_write(Backend const *b, u32 buf_id) {
  if (MATERIALIZE_JIT_SPAN_DEPTH > 0 && b != NULL && buf_id != 0) {
    (void)uop_map_put(&SPAN_WRITES, span_buf_key(b, buf_id), 0);
  }
}

static int materialized_loc_span_holds(void) {
  // The span holds only on the backends kernel_gc_sweep covers (CPU, CUDA): it
  // relies on the sweep detaching each preserved boundary buffer's producer
  // kid, so the depth-first fire reads the materialized leaf instead of
  // re-firing the producer chain.
  if (MATERIALIZE_JIT_SPAN_DEPTH == 0) {
    return 0;
  }
  if (CURRENT_BACKEND == &CPU_BACKEND) return 1;
#ifdef THVM_HAS_CUDA
  if (CURRENT_BACKEND == &CUDA_BACKEND) return 1;
#endif
  return 0;
}
fn void materialized_loc_clear(void);
fn void materialized_loc_jit_span_begin(void) {
  // The depth marks being inside a capture; materialized_loc_span_holds decides
  // per backend whether the clear is deferred.
  if (MATERIALIZE_JIT_SPAN_DEPTH == 0) materialized_loc_clear();
  MATERIALIZE_JIT_SPAN_DEPTH++;
}
fn void materialized_loc_jit_span_end(void) {
  if (MATERIALIZE_JIT_SPAN_DEPTH == 0) return;
  MATERIALIZE_JIT_SPAN_DEPTH--;
  // The span's realizes are done: restore the journal and wipe.
  if (MATERIALIZE_JIT_SPAN_DEPTH == 0) materialized_loc_clear();
}

static inline u32 materialized_loc_hash(u64 loc) {
  loc ^= loc >> 33; loc *= 0xff51afd7ed558ccdULL;
  loc ^= loc >> 33; loc *= 0xc4ceb9fe1a85ec53ULL;
  loc ^= loc >> 33;
  return (u32)loc & (MATERIALIZED_LOC_CAP - 1);
}

// 1 iff the graph under root reads a buffer in SPAN_WRITES.  `memo` holds the
// answer of every node seen, across calls.
static int span_reads_written(Term root, UOpMap *memo) {
  UOpWalk w = {0};
  Term    t, got = 0;
  uop_walk_queue(&w, root);
  while (w.sp > 0) {
    t = w.stack[w.sp - 1];
    if (uop_map_get(memo, t, &got)) {
      w.sp--;
      continue;
    }
    Term hit  = 0;
    int  wait = 0;
    for (u32 i = 0, n = uop_src_count(t); i < n; i++) {
      Term s = term_resolve(uop_src_at(t, i));
      if (term_tag(s) == TAG_TEN) {
        TenDesc const *d = &TENS[term_val(s)];
        hit |= d->backend != NULL && uop_map_get(&SPAN_WRITES, span_buf_key(d->backend, d->buf_id), &got);
      } else if (term_tag(s) == TAG_UOP) {
        if (uop_map_get(memo, s, &got)) {
          hit |= got;
        } else {
          wait = 1;
          uop_walk_queue(&w, s);
        }
      }
    }
    if (!wait) {
      (void)uop_map_put(memo, t, hit);
      w.sp--;
    }
  }
  uop_walk_free(&w);
  return uop_map_get(memo, root, &got) && got != 0;
}

static void materialized_loc_forget(u64 loc, u32 tid);

// At a realize boundary of the span: drop the values the writes since the last
// one made old.
static void materialized_loc_drop_written(void) {
  if (SPAN_WRITES.len == 0) {
    return;
  }
  MaterializedLocEntry *old  = (MaterializedLocEntry *)malloc(sizeof *old * (MATERIALIZED_LOC_LEN + 1));
  UOpMap                memo = {0};
  u32                   n    = 0;
  if (old == NULL) {
    thvm_fatal("materialized_loc_drop_written: out of memory");
  }
  for (u32 i = 0; i < MATERIALIZED_LOC_CAP; i++) {
    MaterializedLocEntry e = MATERIALIZED_LOC_TABLE[i];
    if (e.loc != MATERIALIZED_LOC_EMPTY && span_reads_written(term_new(0, TAG_UOP, e.op, e.loc), &memo)) {
      old[n++] = e;
    }
  }
  for (u32 i = 0; i < n; i++) {
    materialized_loc_forget(old[i].loc, old[i].tid);
  }
  free(old);
  uop_map_free(&memo);
  uop_map_free(&SPAN_WRITES);
}

fn void materialized_loc_clear(void) {
  // Undo this realize's heap rewrites before wiping, so the next realize sees
  // the original graph.  This runs inside a JIT span too: the next realize then
  // re-derives every substitution through materialized_loc_lookup, whose
  // dead-buffer guard re-validates each cached tid.
  subst_journal_restore();
  // Inside a JIT span keep the map; materialized_loc_jit_span_end wipes it.
  if (materialized_loc_span_holds()) {
    materialized_loc_drop_written();
    return;
  }
  uop_map_free(&SPAN_WRITES);
  for (u32 i = 0; i < MATERIALIZED_LOC_CAP; i++) {
    MATERIALIZED_LOC_TABLE[i].loc = MATERIALIZED_LOC_EMPTY;
    MATERIALIZED_LOC_TABLE[i].tid = 0;
  }
  MATERIALIZED_LOC_LEN = 0;
  xpass_shared_tid_reset();
}

// A tensor made after `tid` names its buffer.
fn int ten_buf_retaken(u32 tid) {
  for (u32 i = tid + 1; i < TENS_NEXT; i++) {
    if (TENS[i].buf_id == TENS[tid].buf_id && TENS[i].backend == TENS[tid].backend) {
      return 1;
    }
  }
  return 0;
}

// Free this realize's fp8 -> bf16 cast transients: their one reader, a matmul
// reduce, has fired, but the kloc+0 TAG_TEN cell would make
// mark_heap_rooted_preserve keep the buffer every later realize.  Zero the
// kloc+0 and pin cells and decref the buffer (Metal buffers only).  Skipped
// during a JIT capture, whose pins keep replay-read buffers; result_tid is
// never freed, nor a buffer the memory planner has since given to a later
// output: that TenDesc holds its one reference now.
fn void thvm_free_fp8_transients(u32 result_tid) {
  if (jit_is_capturing()) {
    FP8_TRANSIENT_LEN = 0;
    return;
  }
  for (u32 i = 0; i < FP8_TRANSIENT_LEN; i++) {
    u32 tid  = FP8_TRANSIENT_TIDS[i];
    u64 kloc = FP8_TRANSIENT_KLOCS[i];
    u64 pin  = FP8_TRANSIENT_PINS[i];
    // Unhook the buffer from the heap so the next preserve scan cannot re-mark
    // it.  Both cells are emit scratch (the kernel's output cell and its
    // THeapDiagram pin), unread after the fire.
    if (kloc != 0) heap_set(kloc + 0, 0);
    if (pin  != 0) heap_set(pin,      0);
    if (tid == 0 || tid >= TENS_NEXT || tid == result_tid) continue;
    u32 bid = TENS[tid].buf_id;
    if (bid == 0) continue;
    if (TENS[tid].backend != &METAL_BACKEND) continue;
    if (METAL_BACKEND.buf_refcount(bid) == 1 && ten_buf_retaken(tid)) continue;
    thvm_metal_buf_decref_one(bid);
  }
  FP8_TRANSIENT_LEN = 0;
}

fn u32 materialized_loc_lookup(u64 loc) {
  if (loc == 0) return 0;
  u32 h = materialized_loc_hash(loc);
  for (u32 probe = 0; probe < MATERIALIZED_LOC_CAP; probe++) {
    u32 i = (h + probe) & (MATERIALIZED_LOC_CAP - 1);
    if (MATERIALIZED_LOC_TABLE[i].loc == MATERIALIZED_LOC_EMPTY) return 0;
    if (MATERIALIZED_LOC_TABLE[i].loc == loc) {
      u32 tid = MATERIALIZED_LOC_TABLE[i].tid;
      // A tid at or past TENS_NEXT was recycled: no dangling TAG_TEN.
      if (tid == 0 || tid >= TENS_NEXT) return 0;
      // The cache does not own the tid's buffer: the pool rollback
      // (cpu_buf_pool_rollback_with_preserve) can reclaim it while the entry
      // lingers.  A dead buffer is a miss, so the caller re-materializes
      // instead of binding a drained buffer.
      Backend *b   = TENS[tid].backend;
      u32      bid = TENS[tid].buf_id;
      if (bid == 0) return 0;
      if (b != NULL && b->buf_refcount != NULL && b->buf_refcount(bid) == 0)
        return 0;
      return tid;
    }
  }
  return 0;
}

static void materialized_loc_insert(MaterializedLocEntry e) {
  u64 loc = e.loc;
  if (loc == 0 || e.tid == 0) return;
  // Past half full stop inserting, or lookups degrade to long miss probes.  A
  // missing entry only costs a re-emit.
  if (MATERIALIZED_LOC_LEN * 2 > MATERIALIZED_LOC_CAP) return;
  u32 h = materialized_loc_hash(loc);
  for (u32 probe = 0; probe < MATERIALIZED_LOC_CAP; probe++) {
    u32 i = (h + probe) & (MATERIALIZED_LOC_CAP - 1);
    if (MATERIALIZED_LOC_TABLE[i].loc == MATERIALIZED_LOC_EMPTY) {
      MATERIALIZED_LOC_TABLE[i] = e;
      MATERIALIZED_LOC_LEN++;
      return;
    }
    if (MATERIALIZED_LOC_TABLE[i].loc == loc) {
      // A re-emit in the same pass replaced the kernel: keep the newer tid.
      MATERIALIZED_LOC_TABLE[i] = e;
      return;
    }
  }
}

// Drop loc's entry if it names tid, shifting the probe run after it back so no
// lookup stops early (no tombstones).
static void materialized_loc_forget(u64 loc, u32 tid) {
  u32 mask = MATERIALIZED_LOC_CAP - 1;
  u32 i    = materialized_loc_hash(loc);
  for (;; i = (i + 1) & mask) {
    u64 l = MATERIALIZED_LOC_TABLE[i].loc;
    if (l == MATERIALIZED_LOC_EMPTY) {
      return;
    }
    if (l == loc) {
      break;
    }
  }
  if (MATERIALIZED_LOC_TABLE[i].tid != tid) {
    return;
  }
  for (u32 j = (i + 1) & mask;; j = (j + 1) & mask) {
    MaterializedLocEntry e = MATERIALIZED_LOC_TABLE[j];
    if (e.loc == MATERIALIZED_LOC_EMPTY) {
      break;
    }
    // e may fill the hole at i unless its home lies cyclically in (i, j].
    u32 home = materialized_loc_hash(e.loc);
    if (((j - home) & mask) >= ((j - i) & mask)) {
      MATERIALIZED_LOC_TABLE[i] = e;
      i = j;
    }
  }
  MATERIALIZED_LOC_TABLE[i].loc = MATERIALIZED_LOC_EMPTY;
  MATERIALIZED_LOC_TABLE[i].tid = 0;
  MATERIALIZED_LOC_LEN--;
}

// A failed all-or-nothing emit rewinds TENS_NEXT to tens0, and the next pass
// re-issues those tids to other tensors: an entry the failed attempt cached
// would then bind its loc to another kernel's output (a pass that emits a mask
// before the boundary waiting on a pending write fails, and a later pass reads
// the mask as that write's src).  Drop every entry naming a rewound tid.
static void materialized_loc_purge_from(u32 tens0) {
  u32 keep = 0;
  for (u32 i = 0; i < XPASS_SHARED_TID_LEN; i++) {
    if (XPASS_SHARED_TIDS[i].tid < tens0) {
      XPASS_SHARED_TIDS[keep++] = XPASS_SHARED_TIDS[i];
    }
  }
  XPASS_SHARED_TID_LEN = keep;
  // Open addressing without tombstones: rebuild from the entries that stay.
  u32 n_keep = 0, n_drop = 0;
  for (u32 i = 0; i < MATERIALIZED_LOC_CAP; i++) {
    MaterializedLocEntry e = MATERIALIZED_LOC_TABLE[i];
    if (e.loc != MATERIALIZED_LOC_EMPTY) {
      if (e.tid >= tens0) {
        n_drop++;
      } else {
        n_keep++;
      }
    }
  }
  if (n_drop == 0) {
    return;
  }
  MaterializedLocEntry *kept = (MaterializedLocEntry *)malloc((size_t)(n_keep ? n_keep : 1) * sizeof *kept);
  if (kept == NULL) {
    thvm_fatal("materialized_loc_purge_from: out of memory");
  }
  u32 n_kept = 0;
  for (u32 i = 0; i < MATERIALIZED_LOC_CAP; i++) {
    MaterializedLocEntry e = MATERIALIZED_LOC_TABLE[i];
    if (e.loc != MATERIALIZED_LOC_EMPTY && e.tid < tens0) {
      kept[n_kept++] = e;
    }
    MATERIALIZED_LOC_TABLE[i].loc = MATERIALIZED_LOC_EMPTY;
    MATERIALIZED_LOC_TABLE[i].tid = 0;
  }
  MATERIALIZED_LOC_LEN = 0;
  for (u32 i = 0; i < n_kept; i++) {
    materialized_loc_insert(kept[i]);
  }
  free(kept);
}

// A heap collection (gc_collect) moves every live cell.  This half runs before
// the evacuation, undoing this realize's TAG_TEN substitutions while their
// cells sit at the journaled locs, so the collector copies the original graph;
// restored after the copy, the writes would land in dead from-space.
fn void materialized_loc_gc_before(void) {
  subst_journal_restore();
}

// After the evacuation, before the space swap: re-key the loc -> tid map and
// the shared-tid locs to the moved cells and drop the dead ones.  A JIT span
// keeps the map across realizes, where a stale key would hand an unrelated cell
// a tid.
fn void materialized_loc_gc_after(void) {
  u32 n = 0;
  MaterializedLocEntry *keep = NULL;
  if (MATERIALIZED_LOC_LEN > 0) {
    keep = (MaterializedLocEntry *)malloc(sizeof(MaterializedLocEntry) * MATERIALIZED_LOC_LEN);
  }
  for (u32 i = 0; i < MATERIALIZED_LOC_CAP; i++) {
    if (MATERIALIZED_LOC_TABLE[i].loc == MATERIALIZED_LOC_EMPTY) {
      continue;
    }
    u64 nl = gc_forward_loc(MATERIALIZED_LOC_TABLE[i].loc);
    if (keep != NULL && nl != ~0ull && n < MATERIALIZED_LOC_LEN) {
      keep[n]     = MATERIALIZED_LOC_TABLE[i];
      keep[n].loc = nl;
      n++;
    }
    MATERIALIZED_LOC_TABLE[i].loc = MATERIALIZED_LOC_EMPTY;
    MATERIALIZED_LOC_TABLE[i].tid = 0;
  }
  MATERIALIZED_LOC_LEN = 0;
  for (u32 i = 0; i < n; i++) {
    materialized_loc_insert(keep[i]);
  }
  free(keep);
  for (u32 i = 0; i < XPASS_SHARED_TID_LEN; i++) {
    u64 nl = gc_forward_loc(XPASS_SHARED_TIDS[i].loc);
    if (nl == ~0ull) {
      XPASS_SHARED_TIDS[i].tid = 0;
    } else {
      XPASS_SHARED_TIDS[i].loc = nl;
    }
  }
}

// UOP_COPY device-upload cache: (copy-node loc, target backend) -> uploaded
// tid.  It lives across realizes: a COPY node is hash-consed by its src (a
// stable loc) and the uploaded weight is immutable, so re-realize and JIT
// replay reuse the device buffer.  materialize_copy jit-pins what it caches, so
// the per-realize rollback keeps it.  tinygrad's exec_copy copies into a dest
// Buffer that stays allocated (engine/realize.py:147).
#define COPY_UPLOAD_CACHE_CAP (1u << 12)
typedef struct {
  u64 loc;                                       // copy-node heap loc, 0 = empty
  u32 backend_id;                                // target backend
  u32 tid;                                        // uploaded TenDesc
} CopyUploadSlot;
static CopyUploadSlot COPY_UPLOAD_CACHE[COPY_UPLOAD_CACHE_CAP];

fn void copy_upload_cache_reset(void) {
  memset(COPY_UPLOAD_CACHE, 0, sizeof(COPY_UPLOAD_CACHE));
}

// The copy-node loc and the uploaded tid are per context (the heap and tensor
// counters restart in each), so the context slot is folded into backend_id
// above the backend's own id: the same loc in another context must not hit.
static inline u32 copy_upload_ctx_backend(u32 backend_id) {
  return backend_id | (thvm_context_current() << 16);
}

static inline u32 copy_upload_hash(u64 loc, u32 backend_id) {
  u64 k = loc * 0x9e3779b97f4a7c15ULL + backend_id;
  k ^= k >> 33;
  return (u32)k & (COPY_UPLOAD_CACHE_CAP - 1);
}

static u32 copy_upload_lookup(u64 loc, u32 backend_id) {
  backend_id = copy_upload_ctx_backend(backend_id);
  u32 h = copy_upload_hash(loc, backend_id);
  for (u32 probe = 0; probe < COPY_UPLOAD_CACHE_CAP; probe++) {
    u32 i = (h + probe) & (COPY_UPLOAD_CACHE_CAP - 1);
    if (COPY_UPLOAD_CACHE[i].loc == 0) return 0;
    if (COPY_UPLOAD_CACHE[i].loc == loc
        && COPY_UPLOAD_CACHE[i].backend_id == backend_id)
      return COPY_UPLOAD_CACHE[i].tid;
  }
  return 0;
}

static void copy_upload_insert(u64 loc, u32 backend_id, u32 tid) {
  if (loc == 0 || tid == 0) return;
  backend_id = copy_upload_ctx_backend(backend_id);
  u32 h = copy_upload_hash(loc, backend_id);
  for (u32 probe = 0; probe < COPY_UPLOAD_CACHE_CAP; probe++) {
    u32 i = (h + probe) & (COPY_UPLOAD_CACHE_CAP - 1);
    if (COPY_UPLOAD_CACHE[i].loc == 0
        || (COPY_UPLOAD_CACHE[i].loc == loc
            && COPY_UPLOAD_CACHE[i].backend_id == backend_id)) {
      COPY_UPLOAD_CACHE[i].loc        = loc;
      COPY_UPLOAD_CACHE[i].backend_id = backend_id;
      COPY_UPLOAD_CACHE[i].tid        = tid;
      return;
    }
  }
}

// Resident weight-movement cache (THVM_TC_TRANSPOSE, under which fxLinear feeds
// the matmul `TRealize@Transpose[w]` so the CUDA tiled-WMMA GEMM gets a
// contiguous operand).  That permute is static and rebound by every replay, so
// it is realized once, jit-pinned and read as a stable leaf.  Keyed by
// weight_move_key (upload tid, shape, dtype) and backend: a warmup fills it,
// and a capture reuses the buffer instead of recording a dispatch.
static CopyUploadSlot WEIGHT_MOVE_CACHE[COPY_UPLOAD_CACHE_CAP];

// Parallel to WEIGHT_MOVE_CACHE: the source upload tid each cached transpose
// came from (0 = none), so weight_move_trim_sources can free the source once
// the captured kernels read only the transposed copy.
static u32 WEIGHT_MOVE_SRC[COPY_UPLOAD_CACHE_CAP];

// The source identity again, kept through the trim (which zeroes
// WEIGHT_MOVE_SRC): once the trim has purged the upload's COPY_UPLOAD_CACHE
// entry and freed its buffer, the WL-cached weight term still names the tid,
// and a boundary over it must hit the cached transposed leaf, since a re-emit
// would read the freed upload.
static u32 WEIGHT_MOVE_SRCID[COPY_UPLOAD_CACHE_CAP];

static int weight_move_srcid_has(u32 tid) {
  if (tid == 0) return 0;
  for (u32 i = 0; i < COPY_UPLOAD_CACHE_CAP; i++)
    if (WEIGHT_MOVE_SRCID[i] == tid) return 1;
  return 0;
}

fn void weight_move_cache_reset(void) {
  memset(WEIGHT_MOVE_CACHE, 0, sizeof(WEIGHT_MOVE_CACHE));
  memset(WEIGHT_MOVE_SRC,   0, sizeof(WEIGHT_MOVE_SRC));
  memset(WEIGHT_MOVE_SRCID, 0, sizeof(WEIGHT_MOVE_SRCID));
}

static u32 weight_move_lookup(u64 loc, u32 backend_id) {
  backend_id = copy_upload_ctx_backend(backend_id);
  u32 h = copy_upload_hash(loc, backend_id);
  for (u32 probe = 0; probe < COPY_UPLOAD_CACHE_CAP; probe++) {
    u32 i = (h + probe) & (COPY_UPLOAD_CACHE_CAP - 1);
    if (WEIGHT_MOVE_CACHE[i].loc == 0) return 0;
    if (WEIGHT_MOVE_CACHE[i].loc == loc
        && WEIGHT_MOVE_CACHE[i].backend_id == backend_id)
      return WEIGHT_MOVE_CACHE[i].tid;
  }
  return 0;
}

// Marks a purged entry: a loc = 0 clear would cut the linear-probe chains
// through it.
#define WEIGHT_MOVE_TOMBSTONE (~0ULL)

static void weight_move_insert(u64 loc, u32 backend_id, u32 tid, u32 src_tid) {
  if (loc == 0 || tid == 0) return;
  backend_id = copy_upload_ctx_backend(backend_id);
  u32 h = copy_upload_hash(loc, backend_id);
  for (u32 probe = 0; probe < COPY_UPLOAD_CACHE_CAP; probe++) {
    u32 i = (h + probe) & (COPY_UPLOAD_CACHE_CAP - 1);
    if (WEIGHT_MOVE_CACHE[i].loc == 0
        || (WEIGHT_MOVE_CACHE[i].loc == loc
            && WEIGHT_MOVE_CACHE[i].backend_id == backend_id)) {
      WEIGHT_MOVE_CACHE[i].loc        = loc;
      WEIGHT_MOVE_CACHE[i].backend_id = backend_id;
      WEIGHT_MOVE_CACHE[i].tid        = tid;
      WEIGHT_MOVE_SRC[i]              = src_tid;
      if (src_tid != 0) WEIGHT_MOVE_SRCID[i] = src_tid;
      return;
    }
  }
}

// Purge the entries whose tid an emission-bail TENS_NEXT rewind invalidated
// (thvm_materialize's all-or-nothing rewind): the retry re-issues the tid to
// another tensor, so a stale hit would hand a consumer the wrong buffer and
// shape.
static void weight_move_purge_from(u32 tens_wm) {
  for (u32 i = 0; i < COPY_UPLOAD_CACHE_CAP; i++) {
    if (WEIGHT_MOVE_CACHE[i].loc != 0
        && WEIGHT_MOVE_CACHE[i].loc != WEIGHT_MOVE_TOMBSTONE
        && WEIGHT_MOVE_CACHE[i].tid >= tens_wm) {
      WEIGHT_MOVE_CACHE[i].loc = WEIGHT_MOVE_TOMBSTONE;
      WEIGHT_MOVE_CACHE[i].tid = 0;
      WEIGHT_MOVE_SRC[i]       = 0;
      WEIGHT_MOVE_SRCID[i]     = 0;  // entry invalid: drop the identity too
    }
  }
}

// Remove `tid` from COPY_UPLOAD_CACHE so a later realize that reaches the
// same copy node re-uploads instead of returning a trimmed (freed) tensor.
static void copy_upload_purge_tid(u32 tid) {
  if (tid == 0) return;
  for (u32 i = 0; i < COPY_UPLOAD_CACHE_CAP; i++)
    if (COPY_UPLOAD_CACHE[i].loc != 0 && COPY_UPLOAD_CACHE[i].tid == tid)
      COPY_UPLOAD_CACHE[i].tid = 0;   // hit path treats tid 0 as a miss
}

// Free the source uploads behind every cached transposed weight; call after the
// warmup and the captures, whose kernels read only the pinned transposed leaves
// (a hit skips the transpose kernel, the sources' only reader).  Unpins and
// decrefs each buffer, marks its TenDesc dead (buf_id 0) so every cache guard
// misses, and purges its upload-cache entry so a later miss re-uploads.
// Returns the bytes freed.
fn u64 weight_move_trim_sources(void) {
  u64      freed   = 0;
  Backend *drained = NULL;
  for (u32 i = 0; i < COPY_UPLOAD_CACHE_CAP; i++) {
    u32 src = WEIGHT_MOVE_SRC[i];
    if (src == 0 || WEIGHT_MOVE_CACHE[i].loc == 0
        || WEIGHT_MOVE_CACHE[i].loc == WEIGHT_MOVE_TOMBSTONE) continue;
    WEIGHT_MOVE_SRC[i] = 0;
    if (src >= TENS_NEXT) continue;
    Backend *b   = TENS[src].backend;
    u32      bid = TENS[src].buf_id;
    if (b == NULL || bid == 0) continue;
    // A source that a recorded dispatch reads (a transpose re-derived at a
    // fresh loc during the capture misses the cache and records the upload as
    // an input) is leaf-retained by jit_capture_retain_buf, so a refcount above
    // 1 means a replay reads it.
    if (b->buf_refcount != NULL && b->buf_refcount(bid) > 1) continue;
    u64 nbytes = dtype_storage_bytes(TENS[src].dtype, (u64)TENS[src].view.numel);
    if (b->buf_jit_unpin != NULL) b->buf_jit_unpin(bid);
    if (b->buf_decref   != NULL) b->buf_decref(bid);
    TENS[src].buf_id = 0;              // dead: guards miss, re-upload on demand
    copy_upload_purge_tid(src);
    freed  += nbytes;
    drained = b;
  }
  // CUDA frees are stream-ordered (cuMemFreeAsync on the legacy stream): until
  // the stream drains, the next cuMemAlloc still sees a full device.
  // dispatch_end drains it (a cuCtxSynchronize on CUDA).
  if (freed != 0 && drained != NULL && drained->dispatch_end != NULL)
    drained->dispatch_end();
  return freed;
}

// THVM_WM_TRACE=1: one stderr line per weight-move pin or hit.
static int wm_trace_enabled(void) {
  static int v = -1;
  if (v < 0) { char const *e = getenv("THVM_WM_TRACE"); v = (e && e[0] == '1') ? 1 : 0; }
  return v;
}

// THVM_TC_TRANSPOSE gate.  fxLinear realizes the weight transpose only under
// it, so gating the pin on it keeps realized weight movements elsewhere
// planner-managed.  Read per call, not latched: the WL side sets it per model
// component (off for the text encoder, on for the DiT).
static int tc_weight_pin_enabled(void) {
  char const *e = getenv("THVM_TC_TRANSPOSE");
  return (e != NULL && e[0] == '1');
}

// tid is a live COPY_UPLOAD_CACHE entry.  A realized movement whose input is
// one is a transposed weight, not a per-step activation, so pinning it does not
// leak.
static int copy_upload_has_tid(u32 tid) {
  if (tid == 0) return 0;
  for (u32 i = 0; i < COPY_UPLOAD_CACHE_CAP; i++)
    if (COPY_UPLOAD_CACHE[i].loc != 0 && COPY_UPLOAD_CACHE[i].tid == tid)
      return 1;
  return 0;
}

// Chase a movement boundary's UOp tree (src cell loc+0) through movement ops,
// PAD and CAST to the weight upload under it: a live one (fxLinear's
// Transpose[TUOpCast[upload]]) or a trimmed one (WEIGHT_MOVE_SRCID); anything
// else gives 0, so the chase is also the purity gate.  Chasing the tree, not
// the kernel inputs, works before emission (which a hit skips) and survives
// the WL side re-deriving the movement at fresh locs: the upload tid is stable,
// so (upload, shape, dtype) is the durable key.
static u8 op_is_view_movement(u8 op);
static u32 weight_move_chase_upload(Term t) {
  for (u32 hops = 0; hops < 12; hops++) {
    if (term_tag(t) == TAG_TEN) {
      u32 tid = (u32)term_val(t);
      // A live upload, or a trimmed one whose identity is registered:
      // boundaries over the WL-cached weight term still chase to the tid and
      // must hit.
      return (copy_upload_has_tid(tid) || weight_move_srcid_has(tid)) ? tid : 0;
    }
    if (term_tag(t) != TAG_UOP) return 0;
    u8 op = term_ext(t);
    if (!op_is_view_movement(op) && op != UOP_CAST && op != UOP_PAD
        && op != UOP_FLIP) return 0;
    t = heap_read(term_val(t));           // src is the first heap cell
  }
  return 0;
}

// Durable key of a transposed weight: the upload tid, the movement's output
// shape and dtype (a transpose and a reshape of one weight must not collide).
static u64 weight_move_key(u32 src_tid, Shape const *shape, u32 dtype) {
  u64 k = ((u64)src_tid << 20) ^ ((u64)dtype << 1);
  for (u32 i = 0; i < shape->ndim; i++)
    k = k * 0x100000001b3ULL + shape->dims[i];
  if (k == 0 || k == WEIGHT_MOVE_TOMBSTONE) k = 1;
  return k;
}

// Materialize UOP_COPY[src] onto the COPY's device (else the realize backend)
// as a TAG_TEN.  On the src's own backend it is the identity.  Otherwise the
// bytes are staged through a host buffer into a fresh target buffer, cached by
// (copy loc, backend) and jit-pinned when captured or a disk weight; a
// disk-mmap weight bound for Metal is wrapped in place instead.  tinygrad:
// copy_to_device (uop/ops.py:766-773), the same-device fold
// (schedule/prepare.py:215), exec_copy (engine/realize.py:145-157).
static Term materialize_copy(Term term) {
  u64  loc = term_val(term);
  Term src = heap_read(loc);
  // Read the src's device, shape and dtype before materializing it: a compute
  // src turns into a UOP_KERNEL that no longer carries the device-bearing
  // leaves.
  i32   src_dev   = term_device_in(src);
  Shape src_shape = {0};
  int   shape_ok  = term_shape_in(src, 0, &src_shape);
  u32   src_dtype = DT_FP32;
  term_dtype_in(src, 0, &src_dtype);
  i32   cpy_dev   = uop_copy_device(loc);

  // A host-leaf weight materializes to a TAG_TEN (its bytes exist, so it is
  // uploaded below); a compute src to a UOP_KERNEL not yet fired.
  Term src_mat = thvm_materialize(src);
  if (src_mat != src) heap_set(loc, src_mat);

  // The target is the COPY's explicit device, else the realize backend.  An
  // explicit device's backend is installed on demand; one that cannot compute
  // fails the realize (realize_needs_device), and the COPY lowers on the realize
  // backend only so materialize can finish.
  Backend *target      = (cpy_dev < 0) ? CURRENT_BACKEND : ctx_ensure_backend(cpy_dev);
  if (target == NULL) {
    realize_needs_device(cpy_dev);
    target = CURRENT_BACKEND;
  }
  Backend *src_backend = (src_dev >= 0) ? ctx_ensure_backend(src_dev) : NULL;
  if (src_dev >= 0 && src_backend == NULL) {
    realize_needs_device(src_dev);
  }

  // A compute src: the transfer must run after its kernel.  Across devices it
  // becomes a fire-time cross-backend ASSIGN (interact_assign reads the src's
  // backend and writes the dst's), which wnf fires after the src kernel, as
  // tinygrad's exec_copy runs in schedule order.  On the same device, or an
  // unknown one, the COPY passes through.
  if (term_tag(src_mat) != TAG_TEN) {
    if (shape_ok && src_backend != NULL && src_backend != target) {
      u32 d_tid = tensor_alloc(target, src_shape, src_dtype);
      if (d_tid != 0)
        return uop_binary(UOP_ASSIGN,
                          term_new(0, TAG_TEN, TENS[d_tid].dtype, d_tid),
                          src_mat);
    }
    return src_mat;
  }
  u32 src_tid = (u32)term_val(src_mat);
  if (src_tid == 0 || src_tid >= TENS_NEXT) return src_mat;
  Backend *srcb = TENS[src_tid].backend;
  // Identity: target already holds the src.
  if (target == NULL || target == srcb) return src_mat;
  // A computed-output TEN (producer_kid != 0) on another device is computed at
  // fire too: defer like the UOP_KERNEL case.
  if (TENS[src_tid].producer_kid != 0) {
    u32 d_tid = tensor_alloc(target, TENS[src_tid].view.shape, TENS[src_tid].dtype);
    if (d_tid == 0) return src_mat;
    return uop_binary(UOP_ASSIGN,
                      term_new(0, TAG_TEN, TENS[d_tid].dtype, d_tid),
                      src_mat);
  }
  // Cross-backend cache hit: reuse the prior upload if its buffer is
  // still live (jit-pinned, so pool rollback kept it).
  u32 cached = copy_upload_lookup(loc, target->id);
  if (cached != 0 && cached < TENS_NEXT && TENS[cached].buf_id != 0
      && TENS[cached].backend == target) {
    return term_new(0, TAG_TEN, TENS[cached].dtype, cached);
  }
  // Zero-copy wrap of a disk-mmap weight for Metal: on unified memory
  // newBufferWithBytesNoCopy wraps the mmap pages in place.  The weight's byte
  // offset within the page-aligned map becomes the buffer's byte_offset,
  // applied at every kernel input bind.  Any mismatch (not Metal, not a disk
  // src, a failed wrap, an offset that is no element multiple) stages instead.
  {
    TenDesc *sd = &TENS[src_tid];
    void *map_base = NULL;
    u64   maplen = 0, minor = 0;
    u32   isz = dtype_itemsize(sd->dtype);
    // Default on; THVM_ZEROCOPY=0 disables.  thvm_metal_buf_wrap_external wraps
    // each region once (dedup by host base) and refcounts the borrowed slot.
    // getenv is re-read until it reads disabled, so a WL SetEnvironment before
    // the first upload is honored.
    static int zc_enabled = -1;
    if (zc_enabled != 0) {
      const char *e = getenv("THVM_ZEROCOPY");
      zc_enabled = (e == NULL || e[0] != '0') ? 1 : 0;
    }
    if (zc_enabled && target == &METAL_BACKEND && srcb == &CPU_BACKEND && isz != 0
        && thvm_disk_buf_map_info(sd->buf_id, &map_base, &maplen, &minor)
        && (minor % isz) == 0) {
      int file_fd = -1;
      u64 file_off = 0;
      (void)thvm_disk_buf_file_info(sd->buf_id, &file_fd, &file_off);
      u32 wbid = thvm_metal_buf_wrap_external(map_base, maplen, minor,
                                                  file_fd, file_off);
      if (wbid != 0) {
        // Copy the src's offset-0 leaf view unchanged: the byte offset rides on
        // the wrapped buffer, because the matmul codegen rebuilds a fresh
        // offset-0 leaf view over the raw buffer and would drop an offset baked
        // into the view.
        if (TENS_NEXT >= TENS_CAP) {
          fprintf(stderr, "materialize_copy: out of TenDesc slots for wrap\n");
        } else {
          u32 dwid = TENS_NEXT++;
          TenDesc *dw = &TENS[dwid];
          dw->dtype         = sd->dtype;
          dw->refcount      = 1;
          dw->view          = sd->view;
          dw->prior_views   = NULL;
          dw->nviews        = 0;
          dw->requires_grad = 0;
          dw->grad          = 0;
          dw->assign_kvar_id = 0;
          dw->backend       = target;
          dw->producer_kid  = 0;
          dw->buf_id        = wbid;
          // Under a JIT capture pin and cache the wrap like the staged upload
          // below: every replay rebinds it.  An eager wrap holds no device
          // bytes, so leaving it unpinned only means a re-wrap next pass.
          if (jit_is_capturing()) {
            if (target->buf_jit_pin != NULL) target->buf_jit_pin(wbid);
            copy_upload_insert(loc, target->id, dwid);
          }
          return term_new(0, TAG_TEN, dw->dtype, dwid);
        }
      }
      // Wrap declined: stage the upload.
    }
  }
  TenDesc *sd     = &TENS[src_tid];
  u32      dtype  = sd->dtype;
  u64      numel  = sd->view.numel;
  u64      nbytes = dtype_storage_bytes(dtype, numel);
  void    *stage  = malloc((size_t)nbytes);
  if (stage == NULL) return src_mat;            // OOM: degrade to pass-through
  if (srcb->buf_read(sd->buf_id, stage, nbytes) != 0) {
    free(stage);
    return src_mat;
  }
  int is_disk_weight = (srcb == &CPU_BACKEND)
                    && thvm_disk_buf_is_mapped(sd->buf_id);
  u32 dst_tid = tensor_alloc(target, sd->view.shape, dtype);
  target->buf_write(TENS[dst_tid].buf_id, stage, nbytes);
  free(stage);
  // The device owns the bytes now: drop a disk-mapped src's host pages
  // (MADV_DONTNEED) so the weight set is not resident twice.  The mapping stays
  // valid and re-faults on a later CPU read; thvm_disk_buf_dontneed is a no-op
  // on a non-disk buffer.
  if (srcb == &CPU_BACKEND) thvm_disk_buf_dontneed(sd->buf_id);
  // Pin and cache the upload under a JIT capture (every replay rebinds it) and
  // for a disk-mmap weight even when eager: an unpinned weight is reclaimable
  // by the rollback, and the size-keyed Metal freelist would hand its buffer to
  // a later same-size weight under a binding that still names the first.  The
  // zero-copy wrap is immune (borrowed buffers skip the freelist).  A plain
  // eager intermediate stays unpinned, so the rollback bounds a forward's
  // resident set.
  if (jit_is_capturing() || is_disk_weight) {
    if (target->buf_jit_pin != NULL) target->buf_jit_pin(TENS[dst_tid].buf_id);
    copy_upload_insert(loc, target->id, dst_tid);
  }
  return term_new(0, TAG_TEN, TENS[dst_tid].dtype, dst_tid);
}

// Substitute cached UOp descendants in place with TAG_TEN leaves: a child cell
// holding a UOp at a cached loc is overwritten (and journaled), any other UOp
// child is recursed into.  Stops at a UOP_KERNEL; under an ASSIGN only the src
// is walked.  visited bounds the walk.
static void materialize_subst_cached_rec(Term term, u8 *visited, u64 cap) {
  if (term_tag(term) != TAG_UOP) return;
  u32 op = term_ext(term);
  if (op == UOP_KERNEL) return;
  if (op == UOP_ASSIGN) {
    // ASSIGN(dst, src): dst is a TAG_TEN reference and ASSIGN emits are not
    // cached, so only the src is substituted.
    u64 loc = term_val(term);
    if (loc >= cap || visited[loc]) return;
    visited[loc] = 1;
    Term src = heap_read(loc + 1);
    if (term_tag(src) == TAG_UOP) {
      u32 cached_tid = materialized_loc_lookup(term_val(src));
      if (cached_tid != 0 && subst_journal_record(loc + 1, src)) {
        heap_set(loc + 1, term_new(0, TAG_TEN, TENS[cached_tid].dtype, cached_tid));
        MATERIALIZE_WRITES_RESOLVED++;
      } else {
        materialize_subst_cached_rec(src, visited, cap);
      }
    }
    return;
  }
  u64 loc = term_val(term);
  if (loc >= cap || visited[loc]) return;
  visited[loc] = 1;
  u8 ar = uop_arity((u8)op);
  for (u8 i = 0; i < ar; i++) {
    Term child = heap_read(loc + i);
    if (term_tag(child) != TAG_UOP) continue;
    if (term_ext(child) == UOP_KERNEL) continue;
    u32 cached_tid = materialized_loc_lookup(term_val(child));
    if (cached_tid != 0 && subst_journal_record(loc + i, child)) {
      heap_set(loc + i, term_new(0, TAG_TEN, TENS[cached_tid].dtype, cached_tid));
    } else {
      materialize_subst_cached_rec(child, visited, cap);
    }
  }
}

static void materialize_subst_cached_inplace(Term root) {
  if (term_tag(root) != TAG_UOP) return;
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) return;
  materialize_subst_cached_rec(root, visited, cap);
  free(visited);
}

#define BOUNDARY_DEPTH_INVALID 0xFFFFFFFFu
static u32 BOUNDARY_DEPTH    [BUFFERIZE_NODES_CAP];
// Per boundary, its post-order DFS position from the realize sink, the order
// kernel_fire_by_id dispatches in (producers first, in slot order).
// BOUNDARY_ORDER is sorted by it because the planners recycle a buffer once its
// last reader's position passes, and a (depth, loc) order can diverge from
// dispatch.  tinygrad plans over the linear schedule (schedule/memory.py:28).
// 0xFFFFFFFF = unvisited (an orphan preserved tensor, ordered by depth).
static u32 BOUNDARY_FIRE_SEQ [BUFFERIZE_NODES_CAP];
// Per boundary, the latest BOUNDARY_ORDER position among the kernels that read
// it, so the arena and the freelist recycle a buffer only after its last
// reader fires (a shallower consumer can fire after the deepest one, so a depth
// cannot say).  tinygrad's last_appearance (schedule/memory.py:32).  0 = no
// kernel reads it (the first position reads no boundary): the realize root,
// which the caller reads, or a preserved orphan, never recycled.
static u32 BOUNDARY_LAST_USE_POS [BUFFERIZE_NODES_CAP];

// Per-pass freelist planner on Metal, the freelist analogue of tinygrad's
// memory_plan_rewrite: before each kernel allocates its output, every recorded
// output whose last reader has been emitted goes onto the free-list, and the next
// same-size tensor_alloc pops the same buffer, which both kernels then write.  The
// pass dispatches nothing while it emits (wnf fires the kernels afterwards), so
// metal_buf_freelist_try_pop's memset races no GPU work.  mem_plan_drain pulls
// the leftovers back before anything runs: a launch allocates too (an output
// whose refcount is 0, a temporary) and would take a buffer that a planned
// kernel still writes.
//
// The CPU and CUDA free-lists cannot plan ahead: they move a popped block to a
// fresh buffer id (cpu_buf_freelist_try_pop), so the kernel that had it finds its
// output gone when it launches and allocates a second block.

#define MEM_PLAN_CAP BOUNDARY_ORDER_CAP
// last_use of a cross-pass shared buffer in its producing sub-pass: above any
// BOUNDARY_ORDER position, so mem_plan_push_dead never frees it there.  The last
// consuming sub-pass frees it (xpass_shared_input_plan), the freelist
// counterpart of arena_compute extending a shared slot to the pass end.
#define MEM_PLAN_LAST_USE_NEVER 0xFFFFFFFEu
typedef struct {
  u32      buf_id;
  u32      last_use;      // the last reader's BOUNDARY_ORDER position
  Backend *backend;
  u8       pushed;
  // 1 for a cross-pass shared input freed in its last consuming sub-pass
  // (xpass_shared_input_plan): no later root of the bundle reads it, so it stays
  // on the freelist for them until the whole bundle is planned.
  u8       shared_free;
} MemPlanEntry;

static MemPlanEntry MEM_PLAN[MEM_PLAN_CAP];
static u32          MEM_PLAN_LEN = 0;

// On by default; THVM_METAL_REUSE_BUFS=0 opts out.  Read on every call, not
// latched, so a caller that sets it after earlier plans ran (FluxGenerate's
// fxBoundMemory) still takes effect.
static int mem_plan_metal_enabled(void) {
  char const *e = getenv("THVM_METAL_REUSE_BUFS");
  return (e == NULL || e[0] == '\0') ? 1 : (e[0] != '0');
}

static int mem_plan_backend_enabled(Backend const *b) {
  return b != NULL && b->id == 2 && mem_plan_metal_enabled();
}

// Start a sub-pass's plan, keeping the shared frees of the bundle's earlier
// roots for mem_plan_drain(1).
static void mem_plan_reset(void) {
  u32 keep = 0;
  for (u32 i = 0; i < MEM_PLAN_LEN; i++) {
    if (MEM_PLAN[i].pushed && MEM_PLAN[i].shared_free) MEM_PLAN[keep++] = MEM_PLAN[i];
  }
  MEM_PLAN_LEN = keep;
}

// Pull the planner pushes that no planned output took back off their free-lists:
// a sub-pass's own outputs when it ends (shared 0), the bundle's shared inputs
// once every root is planned (shared 1).  thvm_realize loops materialize and wnf
// to a fixed point, so a push that stayed could also hand the next pass a buffer
// whose TenDesc the chain rule's fresh UOps still reference.
static void mem_plan_drain(u8 shared) {
  for (u32 i = 0; i < MEM_PLAN_LEN; i++) {
    MemPlanEntry *e = &MEM_PLAN[i];
    if (!e->pushed || e->shared_free != shared) continue;
    Backend *b = e->backend;
    if (b == NULL || b->buf_freelist_remove == NULL) continue;
    if (!mem_plan_backend_enabled(b))     continue;
    b->buf_freelist_remove(e->buf_id);
  }
  // Likewise forget the capture-recycle pool's unadopted entries (they stay
  // pinned and allocated for the replay).
  jit_caprecycle_drain();
}

static void mem_plan_record(u32 buf_id, u32 last_use, Backend *b) {
  if (b == NULL || buf_id == 0)              return;
  if (b->buf_freelist_push == NULL)          return;   // backend opts out
  if (!mem_plan_backend_enabled(b))          return;
  if (MEM_PLAN_LEN >= MEM_PLAN_CAP)          return;
  MemPlanEntry *e = &MEM_PLAN[MEM_PLAN_LEN++];
  e->buf_id         = buf_id;
  e->last_use       = last_use;
  e->backend        = b;
  e->pushed         = 0;
  e->shared_free    = 0;
}

// Record a cross-pass shared input for recycling in its last consuming
// sub-pass: mem_plan_push_dead frees it once emission passes its last reader
// there, and it stays free for the bundle's later roots.
static void mem_plan_record_shared_free(u32 buf_id, u32 last_use, Backend *b) {
  if (b == NULL || buf_id == 0)              return;
  if (b->buf_freelist_push == NULL)          return;
  if (!mem_plan_backend_enabled(b))          return;
  if (MEM_PLAN_LEN >= MEM_PLAN_CAP)          return;
  MemPlanEntry *e = &MEM_PLAN[MEM_PLAN_LEN++];
  e->buf_id         = buf_id;
  e->last_use       = last_use;
  e->backend        = b;
  e->pushed         = 0;
  e->shared_free    = 1;
}

// Free a cross-pass shared buffer now: it is dead on entry to this sub-pass,
// read only by earlier siblings.  Its producer and last reader fire before any
// kernel of this pass (which depends on them), so a same-size output here may
// reuse its storage.  The refcount guard matches mem_plan_push_dead's.
static void mem_plan_push_shared_dead(u32 buf_id, Backend *b) {
  if (b == NULL || buf_id == 0)              return;
  if (b->buf_freelist_push == NULL)          return;
  if (!mem_plan_backend_enabled(b))          return;
  if (b->buf_refcount != NULL && b->buf_refcount(buf_id) > 1) return;
  if (MEM_PLAN_LEN >= MEM_PLAN_CAP)          return;
  // A captured (jit-pinned) buffer refuses the freelist: park it on the
  // capture-recycle pool instead.
  if (!jit_caprecycle_push(b, buf_id)) {
    b->buf_freelist_push(buf_id);
  }
  MemPlanEntry *e = &MEM_PLAN[MEM_PLAN_LEN++];
  e->buf_id         = buf_id;
  e->last_use       = MEM_PLAN_LAST_USE_NEVER;   // already pushed
  e->backend        = b;
  e->pushed         = 1;
  e->shared_free    = 1;
}

// Free every recorded buffer whose last reader precedes position pos.
static void mem_plan_push_dead(u32 pos) {
  for (u32 i = 0; i < MEM_PLAN_LEN; i++) {
    MemPlanEntry *e = &MEM_PLAN[i];
    if (e->pushed)                              continue;
    if (e->last_use >= pos)                     continue;
    if (e->buf_id == 0)                         continue;
    Backend *b = e->backend;
    if (b == NULL || b->buf_freelist_push == NULL || !mem_plan_backend_enabled(b)) {
      e->pushed = 1;
      continue;
    }
    // Refcount > 1: another TenDesc aliases the buffer (a view chain), and
    // recycling would pull the bytes from under it.  The post-realize preserve
    // walk and rollback release these.
    if (b->buf_refcount != NULL && b->buf_refcount(e->buf_id) > 1) {
      e->pushed = 1;
      continue;
    }
    // Under a JIT capture the buffer is jit-pinned and the freelist refuses it:
    // park it on the capture-recycle pool, where the next same-size captured
    // output adopts it and the stream records the reuse (tinygrad memory-plans
    // a captured schedule too: jit_lower, engine/jit.py:35).
    if (jit_caprecycle_push(b, e->buf_id)) {
      e->pushed = 1;
      continue;
    }
    // An external buffer (a WL NumericArray import, owns_data 0) may be pushed:
    // cpu_buf_freelist_try_pop never hands one out.
    b->buf_freelist_push(e->buf_id);
    e->pushed = 1;
  }
}

// Per-pass arena planner, a port of tinygrad's memory_plan_rewrite
// (schedule/memory.py:20-62): every plannable output gets a byte offset in one
// arena buffer from a TLSF suballocator fed the open and close events, so
// outputs with disjoint lifetimes share bytes and the peak is the live set.
// The others take a fresh buffer.  The arena lives one realize.  CPU and CUDA
// by default, Metal opt-in (metal_arena_opt_in); arena_tensor_alloc makes each
// view's backend buffer and zeroes its slot.

typedef struct {
  u64 offset;
  u64 nbytes;
  u8  in_arena;        // 1 if this boundary's output lives in the arena
} ArenaSlot;

#define ARENA_SLOTS_CAP BOUNDARY_ORDER_CAP
static ArenaSlot ARENA_SLOTS[ARENA_SLOTS_CAP];
static u32       ARENA_SLOTS_LEN     = 0;
static u64       ARENA_SIZE          = 0;
static u32       ARENA_BUF_ID        = 0;
static u8       *ARENA_DATA          = NULL;   // CPU arena base
#ifdef THVM_HAS_CUDA
static CUdeviceptr ARENA_DPTR        = 0;      // CUDA arena base
#endif

// The Metal arena (offset slices of one shared MTLBuffer) is opt-in,
// THVM_METAL_ARENA=1, unlike the CPU and CUDA ones.  On Metal its payoff is a
// recycling JIT capture that is ICB-safe, so the indirect command buffer can be
// cached and replayed, and that also needs the JIT input uploads in stable
// buffers; without them the arena only adds per-replay planning and zeroing.
static int metal_arena_opt_in(void) {
  static int known = 0, enabled = 0;
  if (!known) {
    char const *e = getenv("THVM_METAL_ARENA");
    enabled = (e != NULL && e[0] == '1');
    known = 1;
  }
  return enabled;
}

static void arena_reset(void) {
  for (u32 i = 0; i < ARENA_SLOTS_LEN; i++) {
    ARENA_SLOTS[i].offset    = 0;
    ARENA_SLOTS[i].nbytes    = 0;
    ARENA_SLOTS[i].in_arena  = 0;
  }
  ARENA_SLOTS_LEN = 0;
  ARENA_SIZE      = 0;
  ARENA_BUF_ID    = 0;
  ARENA_DATA      = NULL;
#ifdef THVM_HAS_CUDA
  ARENA_DPTR      = 0;
#endif
}

typedef struct {
  u32 pos;
  u32 ord_idx;
  u8  is_open;
} ArenaEvent;

static void arena_event_swap(ArenaEvent *a, ArenaEvent *b) {
  ArenaEvent t = *a; *a = *b; *b = t;
}

// Sort by position, opens before closes at the same position, so a boundary
// never takes the bytes of one whose last reader is the boundary just before
// it.  tinygrad sorts closes first (schedule/memory.py:43-44), one step
// tighter.
static void arena_sort_events(ArenaEvent *ev, u32 n) {
  // Insertion sort: n is typically a few hundred events.
  for (u32 i = 1; i < n; i++) {
    for (u32 j = i; j > 0; j--) {
      ArenaEvent *a = &ev[j-1];
      ArenaEvent *b = &ev[j];
      int swap = (a->pos > b->pos)
              || (a->pos == b->pos && a->is_open < b->is_open);
      if (!swap) break;
      arena_event_swap(a, b);
    }
  }
}

static int arena_boundary_is_plannable(u32 ord_idx) {
  // Inside a JIT-capture dedup span a later realize of the step can reuse this
  // output, but the arena plans within one realize and would recycle its bytes
  // mid-step (the jit pin keeps the buf_id alive, not its bytes), so the span
  // allocates every boundary outside the arena.
  if (materialized_loc_span_holds()) return 0;
  u64 loc = BOUNDARY_ORDER[ord_idx];
  u32 binfo = bufferize_info_find(loc);
  if (binfo == 0xFFFFFFFFu) return 0;
  // last_use 0: no realize-boundary consumer (the realize root, a preserved
  // orphan).  tinygrad's held_bufs keep result buffers out of
  // memory_plan_rewrite (schedule/memory.py:12-13).
  if (BOUNDARY_LAST_USE_POS[binfo] == 0) return 0;
  // A root that another root also reads has an in-pass consumer; it is
  // still held (see XPassCCEntry.held).
  if (xpass_is_held(loc)) {
    return 0;
  }
  // Single consumer only.  A multi-consumer output can be aliased through
  // DUP/SUP or read by the next pass of the realize loop's chain rule, which
  // the per-pass BOUNDARY_LAST_USE_POS cannot see.  tinygrad's one-pass schedule
  // has no such limit.
  if (BUFFERIZE_NODES[binfo].consumer_count != 1) return 0;
  return 1;
}

static u64 arena_boundary_nbytes(u32 ord_idx) {
  u64 loc = BOUNDARY_ORDER[ord_idx];
  u32 binfo = bufferize_info_find(loc);
  if (binfo == 0xFFFFFFFFu) return 0;
  u8 op = BUFFERIZE_NODES[binfo].op;
  Term root_term = term_new(0, TAG_UOP, op, loc);
  Shape sh = {0};
  if (!term_shape_in(root_term, 0, &sh)) return 0;
  u32 dtype = DT_FP32;
  term_dtype_in(root_term, 0, &dtype);
  u64 numel = (u64)shape_numel(sh);
  return dtype_storage_bytes(dtype, numel);
}

// Give every plannable boundary a lifetime and a TLSF offset
// (schedule/memory.py:24-53), filling ARENA_SLOTS and ARENA_SIZE.  The arena
// buffer itself comes with the first arena_tensor_alloc, so a pass with nothing
// to plan allocates nothing.
static void arena_compute(void) {
  arena_reset();
  if (BOUNDARY_ORDER_LEN == 0)   return;
  if (CURRENT_BACKEND == NULL)   return;
  int is_cpu   = (CURRENT_BACKEND == &CPU_BACKEND);
  int is_metal = (CURRENT_BACKEND == &METAL_BACKEND) && metal_arena_opt_in();
  int is_cuda  = 0;
#ifdef THVM_HAS_CUDA
  is_cuda = (CURRENT_BACKEND == &CUDA_BACKEND);
#endif
  if (!is_cpu && !is_cuda && !is_metal) return;

  ARENA_SLOTS_LEN = BOUNDARY_ORDER_LEN;
  static u32 first_pos[ARENA_SLOTS_CAP];
  static u32 last_pos [ARENA_SLOTS_CAP];
  static u64 nbytes   [ARENA_SLOTS_CAP];
  static u8  planned  [ARENA_SLOTS_CAP];
  u32 n_planned = 0;
  for (u32 i = 0; i < BOUNDARY_ORDER_LEN; i++) {
    first_pos[i] = i; last_pos[i] = i; nbytes[i] = 0; planned[i] = 0;
    if (!arena_boundary_is_plannable(i)) continue;
    u64 nb = arena_boundary_nbytes(i);
    if (nb == 0) continue;
    u64 loc = BOUNDARY_ORDER[i];
    u32 binfo = bufferize_info_find(loc);
    // The last reader's fire position, not its depth (see
    // BOUNDARY_LAST_USE_POS).
    u32 last_at = BOUNDARY_LAST_USE_POS[binfo];
    if (last_at < i) last_at = i;
    // A boundary two or more top-level roots reach is cached by the first
    // sub-pass and read by a sibling through materialized_loc_lookup, a reader
    // consumer_count cannot see but xpass_is_shared can.  It stays in the arena
    // but lives to the end of the pass, so its bytes hold for every sibling.
    if (xpass_is_shared(loc) && BOUNDARY_ORDER_LEN > 0)
      last_at = BOUNDARY_ORDER_LEN - 1;
    nbytes[i]   = nb;
    last_pos[i] = last_at;
    planned[i]  = 1;
    n_planned++;
  }
  if (n_planned == 0) return;

  static ArenaEvent events[ARENA_SLOTS_CAP * 2];
  u32 n_ev = 0;
  for (u32 i = 0; i < BOUNDARY_ORDER_LEN; i++) {
    if (!planned[i]) continue;
    events[n_ev].pos = first_pos[i]; events[n_ev].ord_idx = i; events[n_ev].is_open = 1; n_ev++;
    events[n_ev].pos = last_pos [i] + 1u; events[n_ev].ord_idx = i; events[n_ev].is_open = 0; n_ev++;
  }
  arena_sort_events(events, n_ev);

  u64 total = 0;
  for (u32 i = 0; i < BOUNDARY_ORDER_LEN; i++) total += nbytes[i];
  if (total == 0) return;
  u64 tlsf_total = total * 2u;
  tlsf_total = tlsf_round_up(tlsf_total, TLSF_BLOCK_SIZE);

  static TlsfAllocator tlsf;
  tlsf_init(&tlsf, tlsf_total);

  u64 peak = 0;
  for (u32 e = 0; e < n_ev; e++) {
    u32 i = events[e].ord_idx;
    if (events[e].is_open) {
      u64 want = tlsf_round_up(nbytes[i], TLSF_BLOCK_SIZE);
      u64 off = tlsf_alloc(&tlsf, want);
      if (off == (u64)-1) {
        // TLSF over twice the total should not run out; if it does, plan
        // nothing and let every emit take a fresh buffer.
        arena_reset();
        tlsf_dispose(&tlsf);
        return;
      }
      ARENA_SLOTS[i].offset    = off;
      ARENA_SLOTS[i].nbytes    = nbytes[i];
      ARENA_SLOTS[i].in_arena  = 1;
      u64 end = off + nbytes[i];
      if (end > peak) peak = end;
    } else {
      tlsf_free(&tlsf, ARENA_SLOTS[i].offset);
    }
  }
  tlsf_dispose(&tlsf);
  ARENA_SIZE = tlsf_round_up(peak, TLSF_BLOCK_SIZE);
}

// Allocate the arena buffer on the first arena-slot request.  It counts toward
// the backend's live bytes and the pool rollback like any buffer.  1 when an
// arena exists.
static int arena_ensure(void) {
  if (ARENA_BUF_ID != 0)        return 1;
  if (ARENA_SIZE == 0)          return 0;
  if (CURRENT_BACKEND == &CPU_BACKEND) {
    // The arena is the planner-bounded working set, not a runaway im2col:
    // exempt from the per-buffer im2col ceiling, still under cpu_buf_alloc's
    // total-live ceiling.
    cpu_arena_alloc_inflight_set(1);
    ARENA_BUF_ID = cpu_buf_alloc(ARENA_SIZE);
    cpu_arena_alloc_inflight_set(0);
    if (ARENA_BUF_ID == 0)      return 0;
    ARENA_DATA = (u8 *)CPU_BUFS[ARENA_BUF_ID].data;
    // skip_freelist: the end-of-realize rollback really frees the arena instead
    // of parking it, where best-fit would hand a pass-sized block to a small
    // request and every later realize would allocate a fresh arena.
    CPU_BUFS[ARENA_BUF_ID].skip_freelist = 1;
    return 1;
  }
#ifdef THVM_HAS_CUDA
  if (CURRENT_BACKEND == &CUDA_BACKEND) {
    cpu_arena_alloc_inflight_set(1);
    ARENA_BUF_ID = cuda_buf_alloc(ARENA_SIZE);
    cpu_arena_alloc_inflight_set(0);
    if (ARENA_BUF_ID == 0)      return 0;
    ARENA_DPTR = cuda_buf_dptr(ARENA_BUF_ID);
    CUDA_BUFS[ARENA_BUF_ID].skip_freelist = 1;
    return 1;
  }
#endif
  if (CURRENT_BACKEND == &METAL_BACKEND) {
    // One shared MTLBuffer for the pass's working set, sliced by the views
    // below; thvm_metal_buf_arena_alloc sets skip_freelist like the CPU and
    // CUDA branches, and shared storage mode lets the view zeroing memset it.
    // The im2col-ceiling exemption matches the CPU branch.  tinygrad:
    // UOp.new_buffer for the arena (schedule/memory.py:56).
    cpu_arena_alloc_inflight_set(1);
    ARENA_BUF_ID = thvm_metal_buf_arena_alloc(ARENA_SIZE);
    cpu_arena_alloc_inflight_set(0);
    if (ARENA_BUF_ID == 0)      return 0;
    return 1;
  }
  return 0;
}

// Allocate a TenDesc whose buf is an external view into the arena.
// Returns 0 on miss (caller falls back to tensor_alloc).
static u32 arena_tensor_alloc(u32 ord_idx, Shape shape, u32 dtype) {
  if (ord_idx >= ARENA_SLOTS_LEN)        return 0;
  if (!ARENA_SLOTS[ord_idx].in_arena)    return 0;
  int is_cpu   = (CURRENT_BACKEND == &CPU_BACKEND);
  int is_metal = (CURRENT_BACKEND == &METAL_BACKEND) && metal_arena_opt_in();
  int is_cuda  = 0;
#ifdef THVM_HAS_CUDA
  is_cuda = (CURRENT_BACKEND == &CUDA_BACKEND);
#endif
  if (!is_cpu && !is_cuda && !is_metal)  return 0;
  if (!arena_ensure())                   return 0;
  if (TENS_NEXT >= TENS_CAP) {
    fprintf(stderr, "arena_tensor_alloc: out of descriptor slots\n");
    exit(1);
  }
  u32 tid = (u32)TENS_NEXT++;
  TenDesc *d = &TENS[tid];
  d->dtype        = dtype;
  d->refcount     = 1;
  d->view         = view_create(shape);
  d->prior_views  = NULL;
  d->nviews       = 0;
  d->requires_grad = 0;
  d->grad         = 0;
  d->assign_kvar_id = 0;
  d->backend      = CURRENT_BACKEND;
  d->producer_kid = 0;
  u64 off    = ARENA_SLOTS[ord_idx].offset;
  u64 nbytes = dtype_storage_bytes(dtype, (u64)d->view.numel);
  if (nbytes == 0) nbytes = 1;
  // Zero the slot, as a fresh buf_alloc is zeroed (calloc, cuMemsetD8, a
  // freelist pop), for kernels that accumulate into their output; this runs at
  // emit, before any kernel of the pass fires.  The view's buffer holds the
  // arena through parent_buf_id (buf_incref, buf_decref), so the arena outlives
  // every view.  tinygrad slices the arena per buffer (schedule/memory.py:57).
  if (is_cpu) {
    memset(ARENA_DATA + off, 0, (size_t)nbytes);
    d->buf_id = cpu_buf_alloc_arena_view(ARENA_DATA + off, nbytes,
                                         ARENA_BUF_ID);
  }
#ifdef THVM_HAS_CUDA
  else if (is_cuda) {
    cuMemsetD8(ARENA_DPTR + off, 0, (size_t)nbytes);
    d->buf_id = cuda_buf_alloc_arena_view(ARENA_DPTR + off, nbytes,
                                          ARENA_BUF_ID);
  }
#endif
  else if (is_metal) {
    // The view shares ARENA_BUF_ID's MTLBuffer at byte_offset off and zeroes
    // its window.  Every kernel bind applies the byte_offset, and Metal
    // hazard-tracks aliasing accesses within one MTLBuffer, so ICB-replayed
    // recycling is correct.  tinygrad: MetalAllocator._offset
    // (runtime/ops_metal.py:185), the arena slice (schedule/memory.py:57).
    d->buf_id = thvm_metal_buf_arena_view(ARENA_BUF_ID, off, nbytes);
    if (d->buf_id == 0) {
      // View alloc failed (table full): roll back the descriptor and miss so
      // the caller falls through to a plain tensor_alloc.
      TENS_NEXT--;
      return 0;
    }
  }
  return tid;
}

// Realize-boundary depth, last use and fire order.

static u32 boundary_depth_rec(u64 loc) {
  u32 idx = bufferize_info_find(loc);
  if (idx == 0xFFFFFFFFu) return 0;
  if (BOUNDARY_DEPTH[idx] != BOUNDARY_DEPTH_INVALID) return BOUNDARY_DEPTH[idx];
  BOUNDARY_DEPTH[idx] = 0;            // cycle guard

  u32 max_up = 0;
  u8  ar     = uop_arity(BUFFERIZE_NODES[idx].op);
  u64 seen[MAX_UOP_SRC] = {0};
  u8  n_seen = 0;
  for (u8 i = 0; i < ar; i++) {
    // term_resolve, as bufferize_walk_rec does, so the topo sort sees
    // the same boundary set.
    Term child = term_resolve(heap_read(loc + i));
    if (term_tag(child) != TAG_UOP)        continue;
    if (term_ext(child) == UOP_KERNEL)     continue;
    u64 cloc = term_val(child);
    u8  dup  = 0;
    for (u8 j = 0; j < n_seen; j++) if (seen[j] == cloc) { dup = 1; break; }
    if (dup) continue;
    seen[n_seen++] = cloc;
    u32 cd = boundary_depth_rec(cloc);
    if (cd > max_up) max_up = cd;
  }
  u32 d = rangeify_unified_bufferize_at(idx) != 0 ? max_up + 1 : max_up;
  BOUNDARY_DEPTH[idx] = d;
  return d;
}

// Raise BOUNDARY_LAST_USE_POS of each buffer read below from_loc to
// visiting_pos, the consuming parent's BOUNDARY_ORDER index, descending through
// the nodes without a kernel: the consuming kernel computes those itself.
// visited holds per-loc epoch stamps; the caller bumps epoch per parent instead
// of clearing it.
static u32 boundary_index_for_loc(u64 loc);
static void boundary_last_use_pos_descend(u64 from_loc, u32 visiting_pos,
                                          u32 *visited, u32 epoch) {
  if (from_loc >= HEAP_NEXT) return;
  if (visited[from_loc] == epoch) return;
  visited[from_loc] = epoch;
  u32 idx = bufferize_info_find(from_loc);
  if (idx == 0xFFFFFFFFu) return;
  if (boundary_index_for_loc(from_loc) != 0xFFFFFFFFu) {
    if (visiting_pos > BOUNDARY_LAST_USE_POS[idx]) {
      BOUNDARY_LAST_USE_POS[idx] = visiting_pos;
    }
    return;
  }
  u8 ar = uop_arity(BUFFERIZE_NODES[idx].op);
  u64 seen[MAX_UOP_SRC] = {0};
  u8  n_seen = 0;
  for (u8 c = 0; c < ar; c++) {
    Term child = term_resolve(heap_read(from_loc + c));
    if (term_tag(child) != TAG_UOP)         continue;
    if (term_ext(child) == UOP_KERNEL)      continue;
    u64 cloc = term_val(child);
    u8  dup  = 0;
    for (u8 j = 0; j < n_seen; j++) if (seen[j] == cloc) { dup = 1; break; }
    if (dup) continue;
    seen[n_seen++] = cloc;
    boundary_last_use_pos_descend(cloc, visiting_pos, visited, epoch);
  }
}

// Fill BOUNDARY_LAST_USE_POS: for the kernel at each BOUNDARY_ORDER position P,
// raise every boundary it reads to P, so each boundary ends at its
// latest-firing reader, where the planners close its lifetime.  Runs
// after topo_sort_boundaries has built BOUNDARY_ORDER and the loc hash.
static void boundary_compute_last_use_pos(void) {
  for (u32 i = 0; i < BUFFERIZE_NODES_CAP; i++) BOUNDARY_LAST_USE_POS[i] = 0;
  if (HEAP_NEXT == 0) return;
  // One u32 per loc: calloc starts the stamps at 0 (never visited), so epochs
  // start at 1.
  u32 *visited = (u32 *)calloc(HEAP_NEXT, sizeof(u32));
  if (visited == NULL) return;
  u32 epoch = 0;
  for (u32 pos = 0; pos < BOUNDARY_ORDER_LEN; pos++) {
    u64 ploc = BOUNDARY_ORDER[pos];
    u32 i = bufferize_info_find(ploc);
    if (i == 0xFFFFFFFFu)                          continue;
    UOpInfo *p = &BUFFERIZE_NODES[i];
    u8 ar = uop_arity(p->op);
    u64 seen[MAX_UOP_SRC] = {0};
    u8  n_seen = 0;
    epoch++;
    for (u8 c = 0; c < ar; c++) {
      Term child = term_resolve(heap_read(p->loc + c));
      if (term_tag(child) != TAG_UOP)         continue;
      if (term_ext(child) == UOP_KERNEL)      continue;
      u64 cloc = term_val(child);
      u8  dup  = 0;
      for (u8 j = 0; j < n_seen; j++) if (seen[j] == cloc) { dup = 1; break; }
      if (dup) continue;
      seen[n_seen++] = cloc;
      boundary_last_use_pos_descend(cloc, pos, visited, epoch);
    }
  }
  free(visited);
}

// Post-order DFS from a UOp loc, children in slot order before the node, as
// kernel_fire_by_id fires a kernel's input producers before the kernel.  Every
// visited bufferize node gets a number, so the order is one global post-order;
// the topo sort reads only the boundaries'.  visited makes each node fire once.
static void boundary_fire_seq_rec(u64 from_loc, u8 *visited, u32 *next_seq) {
  if (from_loc >= HEAP_NEXT) return;
  if (visited[from_loc]) return;
  visited[from_loc] = 1;
  u32 idx = bufferize_info_find(from_loc);
  if (idx == 0xFFFFFFFFu) return;
  u8 ar = uop_arity(BUFFERIZE_NODES[idx].op);
  u64 seen[MAX_UOP_SRC] = {0};
  u8  n_seen = 0;
  for (u8 c = 0; c < ar; c++) {
    Term child = term_resolve(heap_read(from_loc + c));
    if (term_tag(child) != TAG_UOP)    continue;
    if (term_ext(child) == UOP_KERNEL) continue;
    u64 cloc = term_val(child);
    u8  dup  = 0;
    for (u8 j = 0; j < n_seen; j++) if (seen[j] == cloc) { dup = 1; break; }
    if (dup) continue;
    seen[n_seen++] = cloc;
    boundary_fire_seq_rec(cloc, visited, next_seq);
  }
  if (BOUNDARY_FIRE_SEQ[idx] == 0xFFFFFFFFu) {
    BOUNDARY_FIRE_SEQ[idx] = (*next_seq)++;
  }
}

// Fill BOUNDARY_FIRE_SEQ by one post-order DFS from the realize sink.  A node
// it does not reach keeps 0xFFFFFFFF and is ordered by depth.
static void boundary_compute_fire_seq(Term root) {
  for (u32 i = 0; i < BUFFERIZE_NODES_CAP; i++)
    BOUNDARY_FIRE_SEQ[i] = 0xFFFFFFFFu;
  if (HEAP_NEXT == 0) return;
  u8 *visited = (u8 *)calloc(HEAP_NEXT, 1);
  if (visited == NULL) return;
  u32 next_seq = 0;
  boundary_fire_seq_rec(term_val(root), visited, &next_seq);
  free(visited);
}

// A kernel's inputs are the tensors its AST reads, numbered in the order a
// depth-first walk of the stores meets them: tinygrad's split_store
// (schedule/rangeify.py:335-341), whose debuf numbers each buffer at its first
// read (:283-290).

// The UOP_BUFFER (instance slot + 1; 0 is the output's) of the input slot that
// holds tensor `tid`, a new slot at the first read.  tid 0 is a VAR bound by a
// TLam with a shape annotation (the lam_shape side table): kernel_fire_by_id
// finds its tensor through `term` once an APP-LAM has substituted it.  0 when
// the VAR has no shape.
static Term kernel_input(KernelEntry *ke, u32 tid, Term term) {
  for (u32 i = 0; i < ke->n_inputs; i++) {
    if (ke->input_tids[i] == tid && (tid != 0 || ke->input_terms[i] == term)) {
      return ke->cached_lift.in_bufs[i];
    }
  }
  View view;
  u32  dtype = DT_FP32;
  if (tid != 0) {
    view  = TENS[tid].view;
    dtype = TENS[tid].dtype;
  } else {
    // No strides until fire time: a contiguous row of its elements.
    Shape s, row = {0};
    if (!lam_shape_lookup(term_val(term), &s)) {
      return 0;
    }
    row.ndim    = 1;
    row.dims[0] = (u32)shape_numel(s);
    view        = view_create(row);
  }
  u32  slot = ke->n_inputs;
  Term buf  = uop_buffer_inst(UOP_SCOPE_GLOBAL, dtype, view.shape.ndim, view.shape.dims, slot + 1);
  kernel_inputs_reserve(ke, slot + 1);
  ke->input_tids  [slot] = tid;
  ke->input_dtypes[slot] = dtype;
  ke->input_numels[slot] = view.numel;
  ke->input_views [slot] = view;
  ke->input_terms [slot] = term;
  // The address composes the tensor's own views: bind the raw buffer.
  ke->input_chain_composed[slot] = (u8)rangeify_unified_tid_chain_composed(tid);
  ke->cached_lift.in_bufs [slot] = buf;
  ke->n_inputs = ke->cached_lift.n_inputs = slot + 1;
  return buf;
}

// Rewrite rule: a read of a stage, INDEX(stage, idx ..), or of a leaf,
// INDEX_E(TEN or VAR, addr), becomes INDEX_E(input buffer, addr).
static Term kernel_bind_read(Term t, void *ctx) {
  KernelEntry *ke = (KernelEntry *)ctx;
  if (term_ext(t) == UOP_INDEX) {
    u32 bi  = boundary_index_for_bufferize(term_resolve(uop_src_at(t, 0)));
    u32 tid = bi != 0xFFFFFFFFu ? BOUNDARY_TID[bi] : 0;
    if (tid == 0) {
      thvm_fatal("materialize: a kernel reads a stage that has no buffer");
    }
    Term idx[MAX_DIM];
    u32  n = uop_index_n(t);
    for (u32 i = 0; i < n; i++) {
      idx[i] = uop_index_at(t, i);
    }
    Shape const *s = &TENS[tid].view.shape;
    Term addr = ru_build_addr_with_dims(idx, (u8)n, s->ndim == n ? s->dims : NULL);
    return uop_index_e(kernel_input(ke, tid, BOUNDARY_TERM[bi]), addr);
  }
  if (term_ext(t) == UOP_INDEX_E) {
    Term leaf = term_resolve(heap_read(term_val(t) + 0));
    u8   tag  = term_tag(leaf);
    if (tag == TAG_TEN || tag == TAG_VAR) {
      Term buf = kernel_input(ke, tag == TAG_TEN ? (u32)term_val(leaf) : 0, leaf);
      return buf != 0 ? uop_index_e(buf, heap_read(term_val(t) + 1)) : t;
    }
  }
  return t;
}

// Inlining a producer invariant over a reduce axis (a per-channel mean
// broadcast, a bias.expand(...).sum() gradient, a replicate pad's gradient) can
// drop that axis from a body: tinygrad's reduce_unparented (codegen/simplify.py:
// 81-91), which runs on the final kernel.
static Term kernel_reduce_unparented(Term t, void *user) {
  (void)user;
  return ru_reduce_unparented(t);
}

static Term kernel_bind_store(Term store, void *ke) {
  UOpGraphRewriteRule rules[] = {
    { "bind-read", kernel_bind_read },
    { "reduce-unparented", kernel_reduce_unparented },
  };
  return uop_graph_rewrite(store, rules, 2, ke);
}

// ke's slots and lift from the store root rangeify emitted, whose reads become
// reads of input slots.
static Term kernel_bind_inputs(KernelEntry *ke, Term root) {
  return uop_root_map_stores(root, kernel_bind_store, ke);
}

// 1 iff each leaf under a bound root is a buffer, a range or a constant.  A
// pending grad projection, a VAR with no shape or an op rangeify has no
// lowering for gets no kernel: the realize loop runs wnf on the graph instead.
static int kernel_ast_is_bound(Term root) {
  UOpWalk w  = {0};
  int     ok = 1;
  uop_walk_push(&w, root);
  for (Term t; ok && (t = uop_walk_pop(&w)) != 0;) {
    switch (term_ext(t)) {
      case UOP_KERNEL: case UOP_BUFFERIZE: case UOP_INDEX: case UOP_GATHER: case UOP_SCATTER:
      case UOP_ASSIGN: case UOP_COPY: case UOP_DETACH: case UOP_CONTIGUOUS_BACKWARD:
        ok = 0;
        break;
      default:
        break;
    }
    for (u32 i = 0; ok && i < uop_src_count(t); i++) {
      Term s = uop_src_at(t, i);
      ok     = term_tag(s) == TAG_UOP || term_tag(s) == TAG_NUM;
      uop_walk_push(&w, s);
    }
  }
  uop_walk_free(&w);
  return ok;
}

// A simplification can fold a read away: `root` with the slots it still reads
// renumbered from 0, so that a kernel's inputs are the parameters a renderer
// declares for it.
static Term kernel_inputs_compact(KernelEntry *ke, Term root) {
  u32   n    = ke->n_inputs, kept = 0, moved = 0;
  u8   *read = (u8 *)calloc((size_t)n + 1, 1);
  Term *from = (Term *)malloc(((size_t)n + 1) * 2 * sizeof(Term)), *to = from + n + 1;
  if (read == NULL || from == NULL) {
    thvm_fatal("kernel_inputs_compact: out of memory");
  }
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  for (Term t; (t = uop_walk_pop(&w)) != 0;) {
    if (term_ext(t) == UOP_BUFFER && uop_buffer_inst_get(t) <= n) {
      read[uop_buffer_inst_get(t)] = 1;
    }
    for (u32 i = 0; i < uop_src_count(t); i++) {
      uop_walk_push(&w, uop_src_at(t, i));
    }
  }
  uop_walk_free(&w);
  for (u32 i = 0; i < n; i++) {
    if (!read[i + 1]) {
      continue;
    }
    if (kept != i) {
      View const *v = &ke->input_views[i];
      from[moved] = ke->cached_lift.in_bufs[i];
      to[moved]   = uop_buffer_inst(UOP_SCOPE_GLOBAL, ke->input_dtypes[i], v->shape.ndim, v->shape.dims, kept + 1);
      ke->input_tids  [kept] = ke->input_tids  [i];
      ke->input_dtypes[kept] = ke->input_dtypes[i];
      ke->input_numels[kept] = ke->input_numels[i];
      ke->input_views [kept] = ke->input_views [i];
      ke->input_terms [kept] = ke->input_terms [i];
      ke->input_chain_composed[kept] = ke->input_chain_composed[i];
      ke->cached_lift.in_bufs [kept] = to[moved++];
    }
    kept++;
  }
  ke->n_inputs = ke->cached_lift.n_inputs = kept;
  root = uop_substitute(root, from, to, moved);
  free(read);
  free(from);
  return root;
}

// Opcode name for the stderr diagnostics.
static char const *bypass_dbg_op_name(u8 op) {
  switch (op) {
    case UOP_CONST:       return "CONST";
    case UOP_RESHAPE:     return "RESHAPE";
    case UOP_PERMUTE:     return "PERMUTE";
    case UOP_EXPAND:      return "EXPAND";
    case UOP_PAD:         return "PAD";
    case UOP_SHRINK:      return "SHRINK";
    case UOP_FLIP:        return "FLIP";
    case UOP_ADD:         return "ADD";
    case UOP_MUL:         return "MUL";
    case UOP_POW:         return "POW";
    case UOP_THREEFRY:    return "THREEFRY";
    case UOP_NEG:         return "NEG";
    case UOP_RECIP:       return "RECIP";
    case UOP_EXP2:        return "EXP2";
    case UOP_SIN:         return "SIN";
    case UOP_LOG2:        return "LOG2";
    case UOP_SQRT:        return "SQRT";
    case UOP_CMPLT:       return "CMPLT";
    case UOP_CMPEQ:       return "CMPEQ";
    case UOP_REDUCE:      return "REDUCE";
    case UOP_LOAD:        return "LOAD";
    case UOP_ASSIGN:      return "ASSIGN";
    case UOP_CAST:        return "CAST";
    case UOP_BITCAST:     return "BITCAST";
    case UOP_RANGE:       return "RANGE";
    case UOP_INDEX_E:     return "INDEX_E";
    case UOP_IADD:        return "IADD";
    case UOP_IMUL:        return "IMUL";
    case UOP_ILT:         return "ILT";
    case UOP_IWHERE:      return "IWHERE";
    case UOP_INVALID:     return "INVALID";
    case UOP_BUFFER:      return "BUFFER";
    case UOP_STORE:       return "STORE";
    case UOP_BUFFERIZE:   return "BUFFERIZE";
    case UOP_INDEX:       return "INDEX";
    case UOP_DETACH:      return "DETACH";
    case UOP_CONTIGUOUS_BACKWARD: return "CONTIGUOUS_BACKWARD";
    case UOP_GATHER:      return "GATHER";
    case UOP_SCATTER:     return "SCATTER";
    default:              return "?";
  }
}

// BOUNDARY_ORDER: the nodes the unified pass gave a kernel
// (rangeify_unified_bufferize_at), in the fire sequence, which is the dispatch
// order (see BOUNDARY_FIRE_SEQ).
static void topo_sort_boundaries(Term root) {
  BOUNDARY_ORDER_LEN = 0;
  boundary_hash_clear();
  boundary_buf_hash_clear();
  for (u32 i = 0; i < BOUNDARY_ORDER_CAP; i++) BOUNDARY_BUFFERIZE_TERM[i] = 0;
  for (u32 i = 0; i < BUFFERIZE_NODES_CAP; i++)
    BOUNDARY_DEPTH[i] = BOUNDARY_DEPTH_INVALID;
  boundary_depth_rec(term_val(root));
  boundary_compute_fire_seq(root);

  struct { u64 loc; u32 depth; u32 seq; Term buf; } items[BOUNDARY_ORDER_CAP];
  u32 n = 0;
  for (u32 i = 0; i < BUFFERIZE_NODES_LEN && n < BOUNDARY_ORDER_CAP; i++) {
    Term buf = rangeify_unified_bufferize_at(i);
    if (buf == 0) continue;
    items[n].loc   = BUFFERIZE_NODES[i].loc;
    items[n].depth = BOUNDARY_DEPTH[i];
    items[n].seq   = BOUNDARY_FIRE_SEQ[i];
    items[n].buf   = buf;
    n++;
  }
  // Sort by fire sequence (execution order).  Boundaries the DFS did not reach
  // (orphan preserved tensors) keep 0xFFFFFFFF and sort last, by depth and loc.
  for (u32 i = 1; i < n; i++) {
    for (u32 j = i; j > 0; j--) {
      u8 swap;
      if (items[j].seq != items[j-1].seq) {
        swap = (items[j].seq < items[j-1].seq);
      } else if (items[j].depth != items[j-1].depth) {
        swap = (items[j].depth < items[j-1].depth);
      } else {
        swap = (items[j].loc < items[j-1].loc);
      }
      if (!swap) break;
      u64  lt = items[j].loc;   items[j].loc   = items[j-1].loc;   items[j-1].loc   = lt;
      u32  dt = items[j].depth; items[j].depth = items[j-1].depth; items[j-1].depth = dt;
      u32  st = items[j].seq;   items[j].seq   = items[j-1].seq;   items[j-1].seq   = st;
      Term bt = items[j].buf;   items[j].buf   = items[j-1].buf;   items[j-1].buf   = bt;
    }
  }
  for (u32 i = 0; i < n; i++) {
    u32 idx = BOUNDARY_ORDER_LEN++;
    BOUNDARY_ORDER[idx] = items[i].loc;
    BOUNDARY_BUFFERIZE_TERM[idx] = items[i].buf;
    boundary_hash_insert(items[i].loc, idx);
    boundary_buf_hash_insert(items[i].buf, idx);
  }
  // Last-reader positions for the arena planner, once BOUNDARY_ORDER and the
  // loc hash are final.
  boundary_compute_last_use_pos();
}

// The boundary order, for tests.
fn u32 materialize_boundary_count(void)         { return BOUNDARY_ORDER_LEN; }
fn u64 materialize_boundary_at(u32 i)           { return i < BOUNDARY_ORDER_LEN ? BOUNDARY_ORDER[i] : 0; }

// View-only movement ops.  RESHAPE, EXPAND, PERMUTE, SHRINK and FLIP rewrite a
// TenDesc's View instead of allocating a kernel; view_resolve walks a chain
// rooted at a TAG_TEN, one alias TenDesc per layer (tensor_view_of inherits
// buf_id, dtype, backend and producer_kid).  PAD has no view form: it would
// read outside the allocation.

// Collapse runs of stride-compatible axes of v into (merged_dim, stride,
// expand_real_dim) blocks: (s_a, st_a) and (s_b, st_b) merge iff
// `st_a == s_b * st_b`, acting as one axis of s_a * s_b at the inner stride.  A
// unit axis joins its neighbour; a stride-0 block has expand_real_dim 0, so the
// reshape fitter knows it spans no memory.  At most ndim blocks.
typedef struct {
  u32 merged_dim;          // logical size of merged block
  i64 stride;              // stride of the inner-most axis in the block
  u32 expand_real_dim;     // merged_dim if stride!=0 else 0; tracks
                           //   how much memory width the block spans
} MergedDim;

static u32 view_merge_dims(View const *v, MergedDim *out) {
  if (v->shape.ndim == 0) return 0;
  out[0].merged_dim      = v->shape.dims[0];
  out[0].stride          = v->strides[0];
  out[0].expand_real_dim = v->strides[0] ? v->shape.dims[0] : 0;
  u32 n = 1;
  u8 merging = (v->shape.dims[0] == 1);
  for (u32 i = 1; i < v->shape.ndim; i++) {
    u32 s  = v->shape.dims[i];
    i64 st = v->strides[i];
    if (s == 1) continue;                                  // unit axes always merge
    MergedDim *last = &out[n - 1];
    if (merging || last->stride == (i64)s * st) {
      last->merged_dim     *= s;
      last->stride          = st;
      last->expand_real_dim = st ? (merging ? s : last->expand_real_dim * s) : 0;
    } else {
      out[n].merged_dim      = s;
      out[n].stride          = st;
      out[n].expand_real_dim = st ? s : 0;
      n++;
    }
    merging = (s == 1);
  }
  return n;
}

// Reshape into one, possibly non-contiguous, view when the new shape's axes
// split the source's merged blocks (view_merge_dims).  1 on success, 0 when no
// single view exists (the caller then chains views).
static int view_apply_reshape(View const *src, u64 expr_loc, View *out) {
  u32 t_ndim  = (u32)term_val(heap_read(expr_loc + 1));
  Shape ts = {0}; ts.ndim = t_ndim;
  u32 t_numel = 1;
  for (u32 i = 0; i < t_ndim; i++) {
    u32 d = (u32)term_val(heap_read(expr_loc + 2 + i));
    ts.dims[i] = d;                       // shape keeps the kvar-packed extent
    t_numel *= kvar_extent_static(d);     // numel is the worst-case (hi) product
  }
  if (t_numel != src->numel) return 0;
  if (t_ndim > MAX_DIM) return 0;

  // A contiguous source takes canonical strides.
  if (src->contiguous) {
    *out = view_create(ts);
    return 1;
  }

  // A non-contiguous source: express the new shape as strides through the
  // merged blocks, from the trailing axis inward.
  MergedDim merged[MAX_DIM];
  u32 n_merged = view_merge_dims(src, merged);

  i64 strides_rev[MAX_DIM];   // collected back-to-front
  u32 strides_n = 0;
  i32 r_idx = (i32)t_ndim - 1;

  for (i32 mi = (i32)n_merged - 1; mi >= 0 && r_idx >= 0; mi--) {
    u32 acc        = 1;
    i64 new_stride = merged[mi].stride;
    u32 real_dim   = merged[mi].expand_real_dim;
    while (acc < merged[mi].merged_dim
        && acc != merged[mi].merged_dim
        && r_idx >= 0) {
      // A symbolic (kvar) dim contributes its upper bound to the merge math
      // (the buffer layout is worst-case); the shape itself keeps the kvar.
      u32 new_dim = kvar_extent_static(ts.dims[r_idx]);
      r_idx--;
      strides_rev[strides_n++] = new_stride;
      if (new_dim != 1) {
        acc        *= new_dim;
        new_stride *= (acc < real_dim) ? (i64)new_dim : 0;
      }
    }
    if (acc != merged[mi].merged_dim) return 0;   // mismatch: the caller falls back
  }
  // Pad any remaining outer axes with stride 0 (leading 1-dims).
  while ((u32)strides_n < t_ndim) strides_rev[strides_n++] = 0;
  if (strides_n != t_ndim) return 0;

  out->shape = ts;
  out->numel = t_numel;
  out->offset = src->offset;
  for (u32 i = 0; i < t_ndim; i++) out->strides[i] = strides_rev[t_ndim - 1 - i];
  for (u32 i = t_ndim; i < MAX_DIM; i++) out->strides[i] = 0;
  // Contig iff the resulting strides are canonical row-major.
  out->contiguous = 1;
  i64 cs = 1;
  for (i32 i = (i32)t_ndim - 1; i >= 0; i--) {
    if (out->strides[i] != cs) { out->contiguous = 0; break; }
    cs *= (i64)ts.dims[i];
  }
  if (out->offset != 0) out->contiguous = 0;
  return 1;
}

static int view_apply_expand(View const *src, u64 expr_loc, View *out) {
  u32 t_ndim = (u32)term_val(heap_read(expr_loc + 1));
  if (t_ndim < src->shape.ndim) return 0;       // can't drop axes via EXPAND
  Shape ts = {0}; ts.ndim = t_ndim;
  u32 t_numel = 1;
  for (u32 i = 0; i < t_ndim; i++) {
    u32 td = (u32)term_val(heap_read(expr_loc + 2 + i));
    ts.dims[i] = td;                          // shape keeps the kvar-packed extent
    t_numel  *= kvar_extent_static(td);       // hi product (raw kvar would overflow u32)
    // Existing axis: must match exactly or be 1 (broadcast).
    if (i < src->shape.ndim
        && src->shape.dims[i] != td && src->shape.dims[i] != 1) return 0;
  }
  out->shape      = ts;
  out->numel      = t_numel;
  out->offset     = src->offset;
  out->contiguous = (t_numel == src->numel) ? src->contiguous : 0;
  for (u32 i = 0; i < t_ndim; i++) {
    if (i >= src->shape.ndim) out->strides[i] = 0;     // new trailing broadcast axis
    else out->strides[i] = (src->shape.dims[i] == ts.dims[i]) ? src->strides[i] : 0;
  }
  for (u32 i = t_ndim; i < MAX_DIM; i++) out->strides[i] = 0;
  return 1;
}

static int view_apply_permute(View const *src, u64 expr_loc, View *out) {
  // Valid on a non-contiguous source too: only dims and strides reorder.
  Shape ts = {0}; ts.ndim = src->shape.ndim;
  out->offset = src->offset;
  u8 used[MAX_DIM] = {0};
  u8 identity = 1;
  for (u32 i = 0; i < src->shape.ndim; i++) {
    u32 p = (u32)term_val(heap_read(expr_loc + 2 + i));
    if (p >= src->shape.ndim || used[p]) return 0;
    used[p] = 1;
    ts.dims[i]      = src->shape.dims[p];
    out->strides[i] = src->strides[p];
    if (p != i) identity = 0;
  }
  for (u32 i = src->shape.ndim; i < MAX_DIM; i++) out->strides[i] = 0;
  out->shape      = ts;
  out->numel      = src->numel;
  out->contiguous = identity ? src->contiguous : 0;
  return 1;
}

static int view_apply_shrink(View const *src, u64 expr_loc, View *out) {
  // Valid on a non-contiguous source too: the offset grows by begin * stride
  // per axis and the strides stay.
  Shape ts = {0}; ts.ndim = src->shape.ndim;
  i64 add_off = 0;
  u32 t_numel = 1;
  for (u32 i = 0; i < src->shape.ndim; i++) {
    u32 b = (u32)term_val(heap_read(expr_loc + 2 + 2 * i));
    u32 e = (u32)term_val(heap_read(expr_loc + 3 + 2 * i));
    // A kvar-packed begin (KVAR_BASE | id) is a runtime row offset: start_pos of a
    // KV-cache append (`cache_kv[:, :, start_pos:start_pos+seqlen]`, tinygrad's
    // examples/gpt2.py:35).  Resolve it (kvar_set_runtime) before the offset
    // arithmetic.  The caller packs the end as pack(begin) + T, so `e - b` on
    // the raw values is T; decoding the end would read another kvar, since + T
    // bumps the id field.
    if (kvar_extent_is_var(b)) {
      u32 t_len = kvar_extent_is_var(e) ? (e - b) : 0;  // raw delta = slice length
      b = kvar_extent_runtime(b);
      e = b + t_len;
    }
    // A literal begin keeps b and e raw: a `{0, pack(S)}` slice over a symbolic
    // axis (the per-head attention seq shrink) keeps its packed end, so `e - b`
    // stays the symbolic dim, which decoding the end would collapse to a
    // literal.  A sub-slice of a literal axis at a kvar length is not handled.
    if (e <= b || e > src->shape.dims[i]) return 0;
    ts.dims[i] = e - b;
    // numel at the static (hi) bound, as view_create, view_apply_reshape and
    // view_apply_expand size it: `e - b` of a `{0, pack(S)}` slice stays
    // packed, and the raw packed value would overflow the u32 product.
    // ts.dims[i] keeps the packed extent, so the symbolic axis survives.
    t_numel  *= kvar_extent_static(e - b);
    add_off  += (i64)b * src->strides[i];
  }
  out->shape  = ts;
  out->numel  = t_numel;
  out->offset = src->offset + add_off;
  for (u32 i = 0; i < src->shape.ndim; i++) out->strides[i] = src->strides[i];
  for (u32 i = src->shape.ndim; i < MAX_DIM; i++) out->strides[i] = 0;
  // An identity SHRINK (every axis at full extent) keeps the source's
  // contiguous flag; a real one is marked non-contiguous.  A slice marked
  // contiguous would let materialize_root_alias skip the strided gather and
  // return the raw underlying buffer.
  out->contiguous = (t_numel == src->numel) ? src->contiguous : 0;
  return 1;
}

static int view_apply_flip(View const *src, u64 expr_loc, View *out) {
  // Valid on a non-contiguous source too: a flipped axis negates its stride and
  // adds (dim - 1) * stride to the offset.
  u32 mask = (u32)term_val(heap_read(expr_loc + 1));
  out->shape  = src->shape;
  out->numel  = src->numel;
  out->offset = src->offset;
  u8 any = 0;
  for (u32 i = 0; i < src->shape.ndim; i++) {
    if (mask & (1u << i)) {
      out->strides[i] = -src->strides[i];
      out->offset += (i64)(src->shape.dims[i] - 1) * src->strides[i];
      any = 1;
    } else {
      out->strides[i] = src->strides[i];
    }
  }
  for (u32 i = src->shape.ndim; i < MAX_DIM; i++) out->strides[i] = 0;
  out->contiguous = any ? 0 : src->contiguous;
  return 1;
}

// A UOP_CONST as a 1-element TenDesc holding its value, for a view_resolve
// chain that bottoms out at a CONST (an EXPAND lifting a scalar cotangent to
// the target's shape, from interact_grad's leaf rule).
static u32 const_to_tendesc(u64 const_loc) {
  Term num   = heap_read(const_loc);
  u32  dtype = term_ext(num);
  u32  bits  = (u32)term_val(num);
  Shape s = {0}; s.ndim = 1; s.dims[0] = 1;
  u32 tid = tensor_alloc(CURRENT_BACKEND, s, dtype);
  // Write the scalar at its dtype's width.  F32 bits are already IEEE-754;
  // a 64-bit integer is its whole payload, a narrower one narrows the i32.
  u8  buf8;  u16 buf16;  u32 buf32;  u64 buf64;
  f32 fv;
  memcpy(&fv, &bits, sizeof fv);
  void *src = NULL;  u64 nbytes = 0;
  switch (dtype) {
    case DT_BOOL:   buf8  = (u8)(bits & 1);                     src = &buf8;  nbytes = 1; break;
    case DT_INT8:   buf8  = (u8)(i8)(int32_t)bits;              src = &buf8;  nbytes = 1; break;
    case DT_UINT8:  buf8  = (u8)bits;                           src = &buf8;  nbytes = 1; break;
    case DT_INT16:  buf16 = (u16)(i16)(int32_t)bits;            src = &buf16; nbytes = 2; break;
    case DT_UINT16: buf16 = (u16)bits;                          src = &buf16; nbytes = 2; break;
    case DT_INT32:
    case DT_UINT32:
    case DT_FP32:   buf32 = bits;                               src = &buf32; nbytes = 4; break;
    case DT_INT64:
    case DT_UINT64: buf64 = uop_const_payload(term_new(0, TAG_UOP, UOP_CONST, const_loc));
                                                                src = &buf64; nbytes = 8; break;
    // tinygrad realizes a constant in a kernel, and a kernel's fp8 store
    // saturates (codegen/decomp/dtype.py:127-134), so an e5m2 inf payload
    // fills as maxnorm, not inf.
    case DT_FP8E4M3: buf8 = f32_to_fp8e4m3_sat(fv);             src = &buf8;  nbytes = 1; break;
    case DT_FP8E5M2: buf8 = f32_to_fp8e5m2_sat(fv);             src = &buf8;  nbytes = 1; break;
    case DT_FP16:
    case DT_BF16:
    case DT_FP64: {
      // Widen the f32 bits to the target float: lossy for f64 past f32
      // precision, precise enough for the 0.0, 1.0 and log(2) literals the grad
      // chain rule emits.
      static u8 buf_bytes[8];
      from_fp32_lane(buf_bytes, dtype, &fv, 1);
      src = buf_bytes; nbytes = dtype_storage_bytes(dtype, 1);
      break;
    }
    case DT_INT4: {
      static u8 nibble_byte;
      i8 v8 = (i8)((i32)bits);
      pack_int4(&nibble_byte, &v8, 1);
      src = &nibble_byte; nbytes = 1;
      break;
    }
    case DT_UINT4: {
      static u8 nibble_byte;
      u8 v8 = (u8)(bits & 0xFu);
      pack_uint4(&nibble_byte, &v8, 1);
      src = &nibble_byte; nbytes = 1;
      break;
    }
    default:
      // Other dtypes would need a 64-bit payload: zero-fill rather than write
      // past the buffer end.
      buf64 = 0; src = &buf64; nbytes = dtype_storage_bytes(dtype, 1);
      break;
  }
  CURRENT_BACKEND->buf_write(TENS[tid].buf_id, src, nbytes);
  return tid;
}

static u8 op_is_view_movement(u8 op);

static u32 view_resolve_inner(Term t);

// view_resolve walks a movement chain, allocating one alias TenDesc per layer,
// and returns the final tid, or 0 for the caller to emit a kernel.  The source
// must resolve to a TenDesc: a TAG_TEN, a UOP_KERNEL, a UOP_CONST (as a
// 1-element TenDesc) or a view chain rooted at one.  The backend must be
// view-aware.
static u32 view_resolve(Term t) {
  if (CURRENT_BACKEND == NULL || !CURRENT_BACKEND->view_aware) return 0;
  return view_resolve_inner(t);
}

// The alias an AFTER's write lands in, on any backend: no kernel reads it, and
// tensor_assign writes each element where its view puts it.
static u32 view_resolve_dst(Term t) {
  return view_resolve_inner(t);
}

// Whether a write through `view`, a chain of RESHAPE, SHRINK, PERMUTE and FLIP
// over `base` (a buffer, or pending writes into one), lands in one alias of the
// buffer, as materialize_after_dst resolves it once the writes before it fire.
fn int view_store_fits(Term view, Term base, View *out) {
  Term t = term_resolve(view);
  if (t == term_resolve(base)) {
    while (term_tag(t) == TAG_UOP
           && (term_ext(t) == UOP_ASSIGN || term_ext(t) == UOP_AFTER)) {
      t = term_resolve(heap_read(term_val(t) + 0));
    }
    u32 tid = term_tag(t) == TAG_TEN ? (u32)term_val(t) : 0;
    if (tid == 0 || tid >= TENS_NEXT || dtype_is_packed(TENS[tid].dtype)) return 0;
    *out = TENS[tid].view;
    return 1;
  }
  if (term_tag(t) != TAG_UOP) return 0;
  u64  loc = term_val(t);
  View src;
  switch (term_ext(t)) {
    case UOP_RESHAPE: case UOP_SHRINK: case UOP_PERMUTE: case UOP_FLIP:
      if (!view_store_fits(heap_read(loc), base, &src)) return 0;
      break;
    default:
      return 0;
  }
  switch (term_ext(t)) {
    case UOP_RESHAPE: return view_apply_reshape(&src, loc, out);
    case UOP_SHRINK:  return view_apply_shrink (&src, loc, out);
    case UOP_PERMUTE: return view_apply_permute(&src, loc, out);
    default:          return view_apply_flip   (&src, loc, out);
  }
}

static u32 view_resolve_inner(Term t) {
  u8 tag = term_tag(t);
  if (tag == TAG_TEN) {
    u32 tid = (u32)term_val(t);
    // Packed nibble dtypes have no view path: materialize_root_alias's gather
    // moves whole 1, 2, 4 or 8-byte elements.  Declining sends the chain to the
    // kernel path (lower_packed).
    if (tid != 0 && tid < TENS_NEXT && dtype_is_packed(TENS[tid].dtype)) return 0;
    return tid;
  }
  if (tag != TAG_UOP) return 0;

  u8  op  = term_ext(t);
  u64 loc = term_val(t);

  if (op == UOP_KERNEL) {
    Term outbuf = heap_read(loc);
    if (term_tag(outbuf) != TAG_TEN) return 0;
    return (u32)term_val(outbuf);
  }

  // A CONST source becomes a 1-element TenDesc: interact_grad's leaf cotangent
  // lift produces EXPAND(CONST(0|1)) to the target shape, and without this the
  // grad chain stalls as a UOp that never fires.
  if (op == UOP_CONST) return const_to_tendesc(loc);

  // PAD and non-movement ops bail before the walk under them (down a chain of
  // pending writes, an AFTER's buffer state).
  if (!op_is_view_movement(op)) return 0;
  // The source: another movement chain, a CONST, a leaf.
  u32 src_tid = view_resolve_inner(heap_read(loc));
  if (src_tid == 0) return 0;
  View const *src_view = &TENS[src_tid].view;

  View nv = {0};
  int  ok = 0;
  switch (op) {
    case UOP_RESHAPE: ok = view_apply_reshape(src_view, loc, &nv); break;
    case UOP_EXPAND:  ok = view_apply_expand (src_view, loc, &nv); break;
    case UOP_PERMUTE: ok = view_apply_permute(src_view, loc, &nv); break;
    case UOP_SHRINK:  ok = view_apply_shrink (src_view, loc, &nv); break;
    case UOP_FLIP:    ok = view_apply_flip   (src_view, loc, &nv); break;
    default: return 0;                      // PAD + non-movement ops bail
  }
  if (ok) {
    u32 alias = tensor_view_of(src_tid, nv);
    // KV-cache append: a SHRINK whose leading begin is kvar-packed (start_pos)
    // is an in-place cache write's dst.  Stamp the kvar id on the alias, so the
    // JIT ASSIGN replay re-resolves the row at fire (view.offset holds the
    // capture step's).  Read-side `{0, pack(S)}` shrinks have a literal begin.
    if (op == UOP_SHRINK && alias != 0) {
      u32 b0 = (u32)term_val(heap_read(loc + 2));   // axis-0 begin
      if (kvar_extent_is_var(b0)) {
        TENS[alias].assign_kvar_id = kvar_extent_var_id(b0);
      }
    }
    return alias;
  }
  // No single view.  A malformed RESHAPE (a numel mismatch, ndim past MAX_DIM)
  // falls through; a valid one that is not one View (merging a stride-0 axis
  // with a strided one: the _pool im2col reshape), which the kernel-op path
  // cannot materialize over a non-contiguous source, appends a canonical outer
  // View to the source's chain (tensor_view_chain_append), gathered through
  // tendesc_strided_index by the dispatch pre-mat and materialize_root_alias.
  // PERMUTE, SHRINK and FLIP failures are malformed input.
  if (op == UOP_RESHAPE) {
    u32 t_ndim = (u32)term_val(heap_read(loc + 1));
    if (t_ndim <= MAX_DIM) {
      u32 t_numel = 1;
      for (u32 i = 0; i < t_ndim; i++)
        t_numel *= (u32)term_val(heap_read(loc + 2 + i));
      if (t_numel == src_view->numel) {
        Shape ts = {0}; ts.ndim = t_ndim;
        for (u32 i = 0; i < t_ndim; i++)
          ts.dims[i] = (u32)term_val(heap_read(loc + 2 + i));
        View outer = view_create(ts);          // canonical contig outer face
        u32 chained = tensor_view_chain_append(src_tid, outer);
        if (chained != 0) return chained;
      }
    }
  }
  // A malformed reshape, a chain wraparound, a failed non-RESHAPE absorb: emit
  // a kernel op.
  return 0;
}

// True when a UOp opcode is one of the 5 view-only-path movement ops.
static u8 op_is_view_movement(u8 op) {
  return op == UOP_RESHAPE || op == UOP_EXPAND || op == UOP_PERMUTE
      || op == UOP_SHRINK  || op == UOP_FLIP;
}

// Gather a non-contiguous TenDesc into a fresh contiguous copy
// (tendesc_strided_index, or the backend's gather_strided), for a movement root
// that resolves to a view alias the caller reads (wnf expects flat reads).
// record_replay records the gather for a JIT capture's replay.
static Term materialize_root_alias(Term t, int record_replay) {
  if (term_tag(t) != TAG_TEN) return t;
  u32 tid = (u32)term_val(t);
  if (tid == 0 || tid >= TENS_NEXT) return t;
  TenDesc *d = &TENS[tid];
  // Skip the gather only when everything is contiguous: the public view at
  // offset 0 and no view chain, which could map a contiguous outer view through
  // non-contiguous inner ones.
  if (d->view.contiguous && d->view.offset == 0 && d->nviews == 0) return t;

  u32 dst_tid = tensor_alloc(d->backend, d->view.shape, d->dtype);
  if (dst_tid == 0) return t;

  // On-device strided gather where the backend has gather_strided (Metal),
  // avoiding the host read, gather and write, which force a GPU-to-host sync
  // per realize.  It declines (-1) 8-byte elements and chains longer than
  // GATHER_MAX_VIEWS, which take the host loop; the replay tail runs either
  // way.
  int did_device_gather = 0;
  if (d->backend->gather_strided != NULL
      && d->backend->gather_strided(TENS[dst_tid].buf_id, d->buf_id, d) == 0) {
    did_device_gather = 1;
  }

  if (!did_device_gather) {
  // Read up to the largest element index reached: analytic from the strides
  // without a chain, a walk over every element with one.
  u32 max_idx = 0;
  if (d->nviews == 0) {
    i64 m = d->view.offset;
    for (u32 i = 0; i < d->view.shape.ndim; i++) {
      // Resolve a symbolic (kvar) dim to its hi bound: the gather buffer is
      // sized at the worst case; the raw kvar-packed extent would make
      // (dim-1)*stride ~= INT_MAX*stride and corrupt the allocation size.
      u32 dim_s = kvar_extent_static(d->view.shape.dims[i]);
      if (dim_s > 1 && d->view.strides[i] > 0)
        m += (i64)(dim_s - 1) * d->view.strides[i];
    }
    max_idx = (u32)m;
  } else {
    for (u32 k = 0; k < d->view.numel; k++) {
      u32 bidx = tendesc_strided_index(d, k);
      if (bidx > max_idx) max_idx = bidx;
    }
  }
  size_t src_bytes = (size_t)dtype_storage_bytes(d->dtype, (u64)(max_idx + 1));
  size_t dst_bytes = (size_t)dtype_storage_bytes(d->dtype, d->view.numel);
  void  *raw       = malloc(src_bytes);
  void  *dst_host  = malloc(dst_bytes);
  if (raw == NULL || dst_host == NULL) {
    free(raw);
    free(dst_host);
    tensor_release(dst_tid);
    return t;
  }
  d->backend->buf_read(d->buf_id, raw, src_bytes);
  if (d->dtype == DT_FP32) {
    f32 *o = (f32 *)dst_host; f32 *s = (f32 *)raw;
    for (u32 k = 0; k < d->view.numel; k++) o[k] = s[tendesc_strided_index(d, k)];
  } else {
    switch (dtype_itemsize(d->dtype)) {
      case 1: { u8  *o = (u8  *)dst_host, *s = (u8  *)raw;
                for (u32 k = 0; k < d->view.numel; k++) o[k] = s[tendesc_strided_index(d, k)]; break; }
      case 2: { u16 *o = (u16 *)dst_host, *s = (u16 *)raw;
                for (u32 k = 0; k < d->view.numel; k++) o[k] = s[tendesc_strided_index(d, k)]; break; }
      case 4: { u32 *o = (u32 *)dst_host, *s = (u32 *)raw;
                for (u32 k = 0; k < d->view.numel; k++) o[k] = s[tendesc_strided_index(d, k)]; break; }
      case 8: { u64 *o = (u64 *)dst_host, *s = (u64 *)raw;
                for (u32 k = 0; k < d->view.numel; k++) o[k] = s[tendesc_strided_index(d, k)]; break; }
      default:
        free(raw); free(dst_host); tensor_release(dst_tid); return t;
    }
  }
  d->backend->buf_write(TENS[dst_tid].buf_id, dst_host, dst_bytes);
  free(raw);
  free(dst_host);
  }
  // Under a TJit capture this host gather never enters the recorded dispatch
  // stream, so a replay would keep the capture step's bytes when the source is
  // recomputed (a re-firing reduce broadcast) or mutated (a KV cache an append
  // rewrites).  Record a replayable JIT_OP_GATHER into the dst buffer, so each
  // replay re-gathers the live source.
  if (record_replay) {
    jit_capture_record_gather(tid, TENS[dst_tid].buf_id);
  }
  return term_new(0, TAG_TEN, d->dtype, dst_tid);
}

static u32 boundary_index_for_loc(u64 loc) {
  u32 h = boundary_hash_of(loc);
  for (u32 probe = 0; probe < BOUNDARY_HASH_CAP; probe++) {
    u32 i = (h + probe) & (BOUNDARY_HASH_CAP - 1);
    u32 idx = BOUNDARY_HASH[i];
    if (idx == BOUNDARY_HASH_EMPTY) return 0xFFFFFFFFu;
    if (idx < BOUNDARY_ORDER_LEN && BOUNDARY_ORDER[idx] == loc) return idx;
  }
  return 0xFFFFFFFFu;
}

static int ten_is_plain(TenDesc const *d);

// The tensor whose buffer already holds the value of the movement chain t
// row-major from its start, or 0: a boundary that has one needs no kernel.  One
// that resolves to a strided view (a transpose of a tensor) does need it: its
// consumers index a row-major buffer, as tinygrad's a STAGE
// (schedule/indexing.py:92-93).
static u32 stored_tid(Term t) {
  u32 tid = op_is_view_movement((u8)term_ext(t)) ? view_resolve(t) : 0;
  return tid != 0 && tid < TENS_NEXT && ten_is_plain(&TENS[tid]) ? tid : 0;
}

// Does the UOp subtree at loc read TAG_TEN(tid)?  visited makes a shared node
// walked once; stops at UOP_KERNEL (a prior boundary) and TAG_TEN leaves.
static int boundary_refs_tid_rec(u64 loc, u32 tid, u8 *visited, u64 cap) {
  if (loc >= cap) return 0;
  if (visited[loc]) return 0;
  visited[loc] = 1;
  // The node's op (and thus arity) comes from the classifier, not a tag at
  // heap[loc]; walk its slots via that arity.
  u32 binfo = bufferize_info_find(loc);
  if (binfo == 0xFFFFFFFFu) return 0;
  u8 op = BUFFERIZE_NODES[binfo].op;
  if (op == UOP_KERNEL) return 0;
  u8 ar = uop_arity(op);
  for (u8 i = 0; i < ar; i++) {
    Term child = term_resolve(heap_read(loc + i));
    u8 ct = term_tag(child);
    if (ct == TAG_TEN) {
      if (term_val(child) == tid) return 1;
      continue;
    }
    if (ct != TAG_UOP) continue;
    if (term_ext(child) == UOP_KERNEL) continue;
    if (boundary_refs_tid_rec(term_val(child), tid, visited, cap)) return 1;
  }
  return 0;
}

// Free shared buffers in their last consuming sub-pass, after the topo sort and
// before the emit loop.  For each cached shared tid whose last root is this
// sub-pass (MATERIALIZE_CURRENT_ROOT + 1 == last_root): if this pass reads it,
// record it to be freed after the last boundary that reads it; if not, only
// earlier siblings did, so free it now.  Either way it goes right after
// its last cross-root reader, tinygrad's last_appearance
// (schedule/memory.py:32, 44).
static void xpass_shared_input_plan(void) {
  if (XPASS_SHARED_TID_LEN == 0)   return;
  if (BOUNDARY_ORDER_LEN == 0)     return;
  if (!mem_plan_backend_enabled(CURRENT_BACKEND)) return;
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL)             return;
  for (u32 s = 0; s < XPASS_SHARED_TID_LEN; s++) {
    XPassSharedTid *st = &XPASS_SHARED_TIDS[s];
    if (st->last_root != MATERIALIZE_CURRENT_ROOT + 1) continue;
    if (st->tid == 0) continue;
    u32 last = MEM_PLAN_LAST_USE_NEVER;
    for (u32 bi = BOUNDARY_ORDER_LEN; bi-- > 0 && last == MEM_PLAN_LAST_USE_NEVER;) {
      memset(visited, 0, cap);
      if (boundary_refs_tid_rec(BOUNDARY_ORDER[bi], st->tid, visited, cap)) last = bi;
    }
    if (last != MEM_PLAN_LAST_USE_NEVER) {
      mem_plan_record_shared_free(TENS[st->tid].buf_id, last, CURRENT_BACKEND);
    } else {
      // No reader in this last sub-pass or after it: free it now.
      mem_plan_push_shared_dead(TENS[st->tid].buf_id, CURRENT_BACKEND);
    }
  }
  free(visited);
}

// Emit the kernel for the boundary at BOUNDARY_ORDER index bi.  Returns its
// UOP_KERNEL term, a TAG_TEN when a cache or an alias already holds the output,
// or 0 on bail.
static Term emit_kernel_for_boundary(u32 bi) {
  u64 boundary_loc = BOUNDARY_ORDER[bi];
  u32 idx = bufferize_info_find(boundary_loc);
  if (idx == 0xFFFFFFFFu) return 0;

  // A boundary already aliased to an earlier kernel's output (a degenerate
  // movement chain onto the same TenDesc) returns that alias.
  if (BOUNDARY_TID[bi] != 0 && BOUNDARY_TERM[bi] != 0) {
    return BOUNDARY_TERM[bi];
  }

  // A boundary an earlier materialize emitted (an earlier fixpoint iteration,
  // or an earlier CTR child sharing the loc) reuses that buffer, so every
  // consumer reads one copy.  Only inside a realize; a rolled-back tid misses.
  // tinygrad rewrites a realized UOp to its buffer (tensor.py:204-208).
  if (materialized_loc_scope_depth() > 0) {
    u32 cached_tid = materialized_loc_lookup(boundary_loc);
    if (cached_tid != 0) {
      Term ten = term_new(0, TAG_TEN, TENS[cached_tid].dtype, cached_tid);
      BOUNDARY_TID[bi]  = cached_tid;
      BOUNDARY_TERM[bi] = ten;
      return ten;
    }
  }

  u8   op        = BUFFERIZE_NODES[idx].op;
  Term root_term = term_new(0, TAG_UOP, op, boundary_loc);

  Shape out_shape = {0};
  if (!term_shape_in(root_term, 0, &out_shape)) return 0;
  u32 out_dtype = DT_FP32;
  term_dtype_in(root_term, 0, &out_dtype);

  // Freelist planner: push every earlier output whose last reader has emitted,
  // so tensor_alloc below pops a same-size buffer instead of growing the table.
  mem_plan_push_dead(bi);

  // The arena slot arena_compute assigned (memory_plan_rewrite's suballocation,
  // schedule/memory.py:47-52), else a fresh tensor_alloc.  The output lives on
  // the device its UOp names (term_device_in): the device is in the graph, as
  // in tinygrad, and dispatch follows TENS[output_tid].backend, so allocating
  // there runs the kernel there.  The arena is keyed to CURRENT_BACKEND, so a
  // kernel on another device skips it.
  i32      op_dev     = term_device_in(root_term);
  Backend *op_backend = (op_dev < 0) ? CURRENT_BACKEND : ctx_ensure_backend(op_dev);
  if (op_backend == NULL) {
    realize_needs_device(op_dev);
    op_backend = CURRENT_BACKEND;
  }
  // Resident weight-movement hit: a TRealize@Transpose of a resident weight
  // that a warmup or an earlier replay already realized and pinned is reused as
  // a pre-capture leaf instead of re-emitting the permute as a recorded
  // dispatch.  A TenDesc whose buffer is gone (buf_id 0, the trim) misses.
  u32 wm_src = 0;
  if (tc_weight_pin_enabled() && uop_is_movement(op)) {
    wm_src = weight_move_chase_upload(root_term);
    if (wm_src != 0) {
      u64 wm_k    = weight_move_key(wm_src, &out_shape, out_dtype);
      u32 wm_tid  = weight_move_lookup(wm_k, op_backend->id);
      // No refcount guard, unlike materialized_loc_lookup: the cached buffer is
      // jit-pinned, so it is alive even at refcount 0 (the warmup's matmul
      // consumers released it), and the next consumer increfs it.  The
      // COPY_UPLOAD_CACHE hit trusts the pin the same way.
      if (wm_tid != 0 && wm_tid < TENS_NEXT && TENS[wm_tid].buf_id != 0) {
        if (wm_trace_enabled()) {
          fprintf(stderr, "[wm] HIT  src=%u tid=%u buf=%u\n",
                  wm_src, wm_tid, TENS[wm_tid].buf_id);
        }
        Term ten = term_new(0, TAG_TEN, TENS[wm_tid].dtype, wm_tid);
        BOUNDARY_TID [bi] = wm_tid;
        BOUNDARY_TERM[bi] = ten;
        return ten;
      }
    }
  }
  // Nothing to compute (a reshape of a stored tensor): the boundary is that
  // tensor.
  u32 held = stored_tid(root_term);
  if (held != 0) {
    BOUNDARY_TID [bi] = held;
    BOUNDARY_TERM[bi] = term_new(0, TAG_TEN, TENS[held].dtype, held);
    return BOUNDARY_TERM[bi];
  }
  Term root = rangeify_unified_store_root_at(idx);
  if (root == 0) {
    return 0;
  }
  u32 out_tid = (op_backend == CURRENT_BACKEND)
                  ? arena_tensor_alloc(bi, out_shape, out_dtype) : 0;
  // Under a capture, adopt a dead same-size captured intermediate that
  // mem_plan_push_dead parked (the jit pin refused its freelist push) instead
  // of growing the pinned set.  Outside a capture the pop finds nothing.
  if (out_tid == 0) {
    u32 rbid = jit_caprecycle_pop(
        op_backend, dtype_storage_bytes(out_dtype, (u64)shape_numel(out_shape)));
    if (rbid != 0) {
      out_tid = tensor_alloc_adopt(op_backend, out_shape, out_dtype, rbid);
    }
  }
  if (out_tid == 0) {
    out_tid = tensor_alloc(op_backend, out_shape, out_dtype);
  }

  u32 kid     = kernel_alloc();
  KernelEntry *ke = &KERNELS[kid];
  ke->output_tid    = out_tid;
  ke->output_dtype  = out_dtype;
  ke->output_shape  = out_shape;
  ke->output_numel  = TENS[out_tid].view.numel;
  ke->source_uop    = root_term;
  TENS[out_tid].producer_kid = kid;

  // The arange collapse, tinygrad's pm_reduce_simplify (codegen/simplify.py:147),
  // runs right after the rangeify walk (schedule/rangeify.py:356-358): a
  // single-axis SUM REDUCE over a pure RANGE (a triangular-mask arange, cumsum,
  // one-hot) folds to its closed form on the raw RANGE arithmetic.  Each pass
  // below runs on every store of a multi-store (AFTER) root.
  root = kernel_bind_inputs(ke, uop_reduce_arange_collapse(root));
  // A gather or scatter kernel is lowered for, and verified on, the serial CPU
  // backends only: a GPU renderer would spread its loops over threads (racing a
  // scatter's read-modify-write).  Decline loudly; the realize leaves the graph
  // unrealized.
  int gpu_indexed = op_backend != &CPU_BACKEND && uop_dag_has_dynamic_index(root);
  if (gpu_indexed) {
    fprintf(stderr, "thvm: gather/scatter kernels run on the CPU backend "
                    "only; the kernel for a %s boundary was not emitted\n",
            bypass_dbg_op_name(op));
  }
  if (gpu_indexed || !kernel_ast_is_bound(root)) {
    kernel_dealloc_last(kid);
    TENS[out_tid].producer_kid = 0;
    return 0;
  }
  // The gated-load rule, which needs the loads' addresses.
  root = uop_reduce_load_collapse(root);
  // Dense axis ids from 0, after every materialize-time rewrite and before the
  // init snapshot and the fire-time hand_opts, so their axis_id + 1 splits stay
  // contiguous.  A multi-store root or a data-dependent address turns the opt
  // passes off (KernelEntry.no_opts).
  root = uop_dag_own_reduce_axes(uop_sym(root));
  root = uop_simplify_ranges(root);
  root = kernel_inputs_compact(ke, uop_dag_renumber_axes(root));
  ke->no_opts = term_ext(root) == UOP_AFTER || uop_dag_has_dynamic_index(root);
  ke->schedule = &ke->_local_schedule;
  ke->cached_lift.out_buf    = uop_root_store_buf(root);
  ke->cached_lift.store_root = root;
  // Snapshot before runtime opts, so axes_reset_to_default can undo
  // kernel_apply_opt's DAG changes while autotune benches each variant.
  ke->cached_lift_init_root = root;

  u64 kloc = heap_alloc(2);
  heap_set(kloc + 0, term_new(0, TAG_TEN, out_dtype, out_tid));
  heap_set(kloc + 1, term_new(0, TAG_NUM, DT_INT32, kid));
  Term kernel_term = term_new(0, TAG_UOP, UOP_KERNEL, kloc);

  // Pin a heap cell holding the UOP_KERNEL term, so a whole-heap walk
  // (THeapDiagram[]) sees every emitted kernel, not only the sink the WL handle
  // reaches; the others live only in BOUNDARY_TERM.  One read-only cell per
  // kernel.
  u64 pin = heap_alloc(1);
  heap_set(pin, kernel_term);

  BOUNDARY_TID [bi] = out_tid;
  BOUNDARY_TERM[bi] = kernel_term;

  // An fp8-cast transient: record its bf16 tid so the end of the realize frees
  // it (its only reader is the matmul reduce that fires this realize), before
  // mark_heap_rooted_preserve keeps it through the kloc+0 cell.
  {
    u32 tbinfo = bufferize_info_find(boundary_loc);
    if (tbinfo != 0xFFFFFFFFu
        && (BUFFERIZE_NODES[tbinfo].reasons & BUFFERIZE_REASON_FP8_TRANSIENT)
        && out_tid != 0 && FP8_TRANSIENT_LEN < FP8_TRANSIENT_CAP) {
      FP8_TRANSIENT_TIDS [FP8_TRANSIENT_LEN] = out_tid;
      FP8_TRANSIENT_KLOCS[FP8_TRANSIENT_LEN] = kloc;
      FP8_TRANSIENT_PINS [FP8_TRANSIENT_LEN] = pin;
      FP8_TRANSIENT_LEN++;
    }
  }

  // Record the output for freelist recycling, except with BOUNDARY_LAST_USE_POS 0
  // (the realize root or a preserved orphan, which the caller reads
  // afterwards), a multi-consumer output (aliased through DUP/SUP, or read
  // outside the tracked DAG by an optimizer's UOP_ASSIGN) or a held root.  A
  // cross-pass shared boundary looks single-consumer here while a sibling reads
  // its cached tid: record it with MEM_PLAN_LAST_USE_NEVER and hand its tid to
  // the consuming sub-pass (xpass_shared_input_plan), as tinygrad closes a
  // lifetime after its last appearance in the whole schedule
  // (schedule/memory.py:28-32, 44).
  if (BOUNDARY_LAST_USE_POS[idx] > 0
      && BUFFERIZE_NODES[idx].consumer_count == 1
      && !xpass_is_held(boundary_loc)) {
    if (xpass_is_shared(boundary_loc)) {
      mem_plan_record(TENS[out_tid].buf_id, MEM_PLAN_LAST_USE_NEVER,
                      CURRENT_BACKEND);
      xpass_shared_tid_add(out_tid, xpass_last_root(boundary_loc), boundary_loc);
    } else {
      mem_plan_record(TENS[out_tid].buf_id, BOUNDARY_LAST_USE_POS[idx],
                      CURRENT_BACKEND);
    }
  }

  // Pin and cache a realized movement whose source is a resident weight upload
  // (wm_src, set only under THVM_TC_TRANSPOSE when the chase proves a pure
  // movement or cast of an upload), so a capture reads it as a stable leaf (see
  // WEIGHT_MOVE_CACHE).  An activation movement (Transpose[attn @ Wv]) fails
  // the chase at its compute UOp and stays planner-managed.
  if (wm_src != 0 && op_backend->buf_jit_pin != NULL) {
    {
      // An arena view output (owns_data 0) would not protect the arena, which
      // the rollback frees at the end of the realize, so the pinned view would
      // dangle on the next realize's hit.  The kernel has not fired and its
      // fire re-reads TENS[out_tid].buf_id, so swap in a fresh owned buffer for
      // the pin.
      u32 wm_bid  = TENS[out_tid].buf_id;
      u32 wm_root = (op_backend->buf_storage_root != NULL)
                      ? op_backend->buf_storage_root(wm_bid) : wm_bid;
      int wm_ok = 1;
      if (wm_root != wm_bid) {
        u64 wm_nbytes = dtype_storage_bytes(out_dtype,
                                            (u64)shape_numel(out_shape));
        u32 nb = op_backend->buf_alloc(wm_nbytes);
        if (nb != 0) {
          if (op_backend->buf_decref != NULL) op_backend->buf_decref(wm_bid);
          TENS[out_tid].buf_id = nb;
        } else {
          wm_ok = 0;                       // OOM: stay planner-managed
        }
      }
      if (wm_ok) {
        op_backend->buf_jit_pin(TENS[out_tid].buf_id);
        // Hold a TenDesc reference: the buffer is pinned, but once the warmup's
        // matmul consumer releases the tid, its refcount-0 slot could go to
        // another tensor under the cache.  Uploads are WL-referenced weights; a
        // realized transpose is an anonymous intermediate, so the cache holds
        // its ref.
        TENS[out_tid].refcount++;
        // Record the source upload for weight_move_trim_sources: with the
        // durable key every re-derivation of this transpose hits, even inside a
        // capture, so no recorded dispatch binds the upload and trimming it is
        // safe.  Never for a pin made during a capture: that first derivation
        // is a recorded dispatch whose replay reads the upload.
        weight_move_insert(weight_move_key(wm_src, &out_shape, out_dtype),
                           op_backend->id, out_tid,
                           jit_is_capturing() ? 0 : wm_src);
        if (wm_trace_enabled()) {
          fprintf(stderr,
              "[wm] PIN  src=%u tid=%u buf=%u swap=%d nbytes=%llu ndim=%u d0=%u d1=%u cap=%d\n",
              wm_src, out_tid, TENS[out_tid].buf_id,
              (wm_root != wm_bid),
              (unsigned long long)dtype_storage_bytes(out_dtype, (u64)shape_numel(out_shape)),
              out_shape.ndim, out_shape.ndim > 0 ? out_shape.dims[0] : 0,
              out_shape.ndim > 1 ? out_shape.dims[1] : 0,
              jit_is_capturing());
        }
      }
    }
  }

  // Cache loc -> tid for later sub-passes (MATERIALIZED_LOC_TABLE).
  materialized_loc_insert((MaterializedLocEntry){boundary_loc, out_tid, op});

  return kernel_term;
}

// An AFTER's write through a view of its buffer: the view becomes a TAG_TEN
// alias of the buffer, where interact_assign writes.  A view over a write still
// pending (another AFTER) stays until that one fires and reduces to the buffer,
// or until the write's src kernel stores through it (store_target_view_dst).
static void materialize_after_dst(u64 aloc) {
  Term dst = heap_read(aloc + 0);
  if (term_tag(dst) == TAG_UOP && op_is_view_movement(term_ext(dst))) {
    u32 alias = view_resolve_dst(dst);
    if (alias != 0) {
      heap_set(aloc + 0, term_new(0, TAG_TEN, TENS[alias].dtype, alias));
      MATERIALIZE_WRITES_RESOLVED++;
    }
  }
}

// A write chained onto a pending one, ASSIGN(ASSIGN or AFTER, src) (py's second
// assign, tinygrad's store into the first write's AFTER): wnf fires the dst
// first, so its src compiles too.
static void materialize_dst_chain(u64 loc) {
  Term dst = heap_read(loc + 0);
  if (term_tag(dst) != TAG_UOP || (term_ext(dst) != UOP_ASSIGN && term_ext(dst) != UOP_AFTER)) {
    return;
  }
  Term dst_mat = thvm_materialize(dst);
  if (dst_mat != dst) heap_set(loc + 0, dst_mat);
}

// 1 iff kernel kid, or a kernel feeding it, reads buffer buf of backend b.  A
// symbolic slot, bound only at fire time, counts as a read.
static u32 KRB_STAMP[KERNELS_CAP];
static u32 KRB_GEN = 0;
static int kernel_reads_buf(u32 kid, Backend *b, u32 buf) {
  if (++KRB_GEN == 0) {
    memset(KRB_STAMP, 0, sizeof KRB_STAMP);
    KRB_GEN = 1;
  }
  u32 cap = 64, n = 0;
  u32 *stack = (u32 *)malloc(cap * sizeof(u32));
  if (stack == NULL) {
    return 1;
  }
  stack[n++] = kid;
  KRB_STAMP[kid] = KRB_GEN;
  int hit = 0;
  while (n > 0 && !hit) {
    KernelEntry const *ke = &KERNELS[stack[--n]];
    for (u32 i = 0; i < ke->n_inputs && !hit; i++) {
      u32 tid = ke->input_tids[i];
      if (tid == 0 || tid >= TENS_NEXT) {
        hit = 1;
        break;
      }
      if (TENS[tid].backend == b && TENS[tid].buf_id == buf) {
        hit = 1;
        break;
      }
      u32 pk = TENS[tid].producer_kid;
      if (pk == 0 || pk >= KERNELS_NEXT || KRB_STAMP[pk] == KRB_GEN) {
        continue;
      }
      KRB_STAMP[pk] = KRB_GEN;
      if (n == cap) {
        cap *= 2;
        u32 *grown = (u32 *)realloc(stack, cap * sizeof(u32));
        if (grown == NULL) {
          hit = 1;
          break;
        }
        stack = grown;
      }
      stack[n++] = pk;
    }
  }
  free(stack);
  return hit;
}

// 1 iff kernel kp feeds kernel kid, so a fire of kid runs kp first.
static int kernel_feeds(u32 kp, u32 kid) {
  if (++KRB_GEN == 0) {
    memset(KRB_STAMP, 0, sizeof KRB_STAMP);
    KRB_GEN = 1;
  }
  u32 cap = 64, n = 0;
  u32 *stack = (u32 *)malloc(cap * sizeof(u32));
  if (stack == NULL) {
    return 0;
  }
  stack[n++] = kid;
  KRB_STAMP[kid] = KRB_GEN;
  int hit = 0;
  while (n > 0 && !hit) {
    KernelEntry const *ke = &KERNELS[stack[--n]];
    for (u32 i = 0; i < ke->n_inputs && !hit; i++) {
      u32 tid = ke->input_tids[i];
      u32 pk  = tid != 0 && tid < TENS_NEXT ? TENS[tid].producer_kid : 0;
      hit = pk != 0 && pk == kp;
      if (hit || pk == 0 || pk >= KERNELS_NEXT || KRB_STAMP[pk] == KRB_GEN) {
        continue;
      }
      KRB_STAMP[pk] = KRB_GEN;
      if (n == cap) {
        cap *= 2;
        u32 *grown = (u32 *)realloc(stack, cap * sizeof(u32));
        if (grown == NULL) {
          break;
        }
        stack = grown;
      }
      stack[n++] = pk;
    }
  }
  free(stack);
  return hit;
}

// The tensor a write into dst stores to: dst itself, or, when dst is earlier
// writes into one buffer (py's second x += 1, tinygrad's store into the first
// write's AFTER, which its assign walks down to the buffer, tensor.py:259-262),
// the buffer, once each of those writes fired this pass or its src kernel
// stores there (materialize_store_target): into its dst for an ASSIGN, through
// a view of the buffer for an AFTER's write.  *after is the nearest such kernel
// still to run, which a store into the result must follow.  0 for a write
// still to land some other way.
static Term store_target_dst(Term dst, u32 *after) {
  u32      want = 0, wbuf = 0;
  Backend *wb   = NULL;
  *after = 0;
  for (;;) {
    dst = term_resolve(dst);
    if (term_tag(dst) == TAG_TEN) {
      u32 t      = (u32)term_val(dst);
      int buf_ok = wb == NULL
                   || (t != 0 && t < TENS_NEXT && TENS[t].backend == wb && TENS[t].buf_id == wbuf);
      return (want == 0 || t == want) && buf_ok ? dst : 0;
    }
    if (term_tag(dst) != TAG_UOP || (term_ext(dst) != UOP_ASSIGN && term_ext(dst) != UOP_AFTER)) {
      return 0;
    }
    u64  l    = term_val(dst);
    int  view = term_ext(dst) == UOP_AFTER;
    Term w    = view ? term_resolve(heap_read(l + 1)) : dst;
    if (term_tag(w) != TAG_UOP || term_ext(w) != UOP_ASSIGN) {
      return 0;
    }
    if (assign_fire_claimed(term_val(w))) {
      dst = heap_read(l + 0);
      continue;
    }
    Term src = term_resolve(heap_read(term_val(w) + 1));
    if (term_tag(src) != TAG_UOP || term_ext(src) != UOP_KERNEL) {
      return 0;
    }
    Term out = heap_read(term_val(src) + 0);
    u32  kid = (u32)term_val(heap_read(term_val(src) + 1));
    if (term_tag(out) != TAG_TEN || kid == 0 || kid >= KERNELS_NEXT) {
      return 0;
    }
    KernelEntry const *ke = &KERNELS[kid];
    u32                ot = (u32)term_val(out);
    if (!ke->stores_target || ke->stripped || ke->output_tid != ot || ot == 0 || ot >= TENS_NEXT) {
      return 0;
    }
    if (view) {
      Term wd = term_resolve(heap_read(term_val(w) + 0));
      if (term_tag(wd) != TAG_TEN || (u32)term_val(wd) != ot
          || (wb != NULL && (TENS[ot].backend != wb || TENS[ot].buf_id != wbuf))) {
        return 0;
      }
      wb   = TENS[ot].backend;
      wbuf = TENS[ot].buf_id;
    } else {
      if (want != 0 && ot != want) {
        return 0;
      }
      want = ot;
    }
    if (*after == 0 && !ke->dispatched) {
      *after = kid;
    }
    dst = heap_read(l + 0);
  }
}

// A TEN whose producing kernel has not run, read where no kernel dispatch
// fires it (the realize root, the src of a write), as AFTER(ten, KERNEL k):
// wnf fires k before it reads ten, as tinygrad's AFTER(buffer, store).  A
// reader inside a kernel needs none of this: the dispatch fires its inputs'
// producers.
static Term materialize_after_producer(Term ten) {
  if (term_tag(ten) != TAG_TEN) return ten;
  u32 tid = (u32)term_val(ten);
  if (tid == 0 || tid >= TENS_NEXT) return ten;
  u32 kid = TENS[tid].producer_kid;
  if (kid == 0 || kid >= KERNELS_NEXT || KERNELS[kid].dispatched) return ten;
  u32 out = KERNELS[kid].output_tid;
  u64 kloc = heap_alloc(2);
  heap_set(kloc + 0, term_new(0, TAG_TEN, TENS[out].dtype, out));
  heap_set(kloc + 1, term_new(0, TAG_NUM, DT_INT32, kid));
  return uop_after(ten, term_new(0, TAG_UOP, UOP_KERNEL, kloc));
}

// A read of ASSIGN(dst, src) whose src compiled to a kernel K reads K's
// output, the value the write stores, so the reader compiles in this pass
// instead of after the write fires: tinygrad schedules a read of AFTER(buf,
// STORE) with the store (schedule/__init__.py:57-65), where thvm took one
// realize iteration per pending write in a chain.  The output TEN's
// producer_kid fires K before the reader, and the write fires right after K
// first runs (KernelEntry.post_write).  Not when K reads dst's buffer, even
// through an earlier kernel: K re-fires after the write, reading the written
// state, so its readers must read the copy.  A K that stores into dst
// (materialize_store_target) is the write: the reader reads dst through an
// alias whose producer is K, as tinygrad's reader of AFTER(buffer, STORE) reads
// the buffer once the store ran, and nothing is copied; a dst that is an
// earlier write K stores through stands for the buffer (store_target_dst).
// Returns the TEN to read, or 0 to keep the read.
static Term materialize_write_forward(u64 cloc) {
  Term dst     = term_resolve(heap_read(cloc + 0));
  Term src     = term_resolve(heap_read(cloc + 1));
  int  chained = term_tag(dst) != TAG_TEN;
  u32  after   = 0;
  if (chained) {
    dst = store_target_dst(dst, &after);
  }
  if (dst == 0 || term_tag(src) != TAG_UOP || term_ext(src) != UOP_KERNEL) {
    return 0;
  }
  Term out = heap_read(term_val(src) + 0);
  u32  kid = (u32)term_val(heap_read(term_val(src) + 1));
  if (term_tag(out) != TAG_TEN || kid == 0 || kid >= KERNELS_NEXT) {
    return 0;
  }
  KernelEntry *ke = &KERNELS[kid];
  Term         a  = term_new(0, TAG_UOP, UOP_ASSIGN, cloc);
  if (ke->post_write == a) {
    return out;
  }
  u32 dt = (u32)term_val(dst), ot = (u32)term_val(out);
  if (ke->stores_target && ke->output_tid == dt && ot == dt && !ke->dispatched && !ke->stripped) {
    u32 alias = tensor_view_of(dt, TENS[dt].view);
    if (alias == 0) {
      return 0;
    }
    TENS[alias].producer_kid = kid;
    return term_new(0, TAG_TEN, TENS[dt].dtype, alias);
  }
  if (chained || ke->post_write != 0 || ke->dispatched || ke->stripped || ke->stores_target
      || dt == 0 || dt >= TENS_NEXT || ot == 0 || ot >= TENS_NEXT) {
    return 0;
  }
  TenDesc const *dd = &TENS[dt];
  TenDesc const *od = &TENS[ot];
  Shape as;
  u32   adt = 0;
  if (!term_shape_in(a, 0, &as) || !term_dtype_in(a, 0, &adt) || adt != od->dtype
      || dd->dtype != od->dtype || dd->backend != od->backend
      || as.ndim != od->view.shape.ndim) {
    return 0;
  }
  for (u32 d = 0; d < as.ndim; d++) {
    if (as.dims[d] != od->view.shape.dims[d]) {
      return 0;
    }
  }
  if (dd->buf_id != 0 && kernel_reads_buf(kid, dd->backend, dd->buf_id)) {
    return 0;
  }
  ke->post_write = a;
  return out;
}

// A read of AFTER(node, ASSIGN(view, src)) whose src kernel K stores through
// the view into node's buffer (materialize_store_target) reads the buffer once
// K ran: an alias whose producer is K, as tinygrad's reader of AFTER(buffer,
// STORE) reads the buffer after the store (schedule/__init__.py:57-65).  K
// follows every earlier write into the buffer still to land
// (store_target_dst), so its fire lands them all.  0 keeps the read, which
// waits for the write to fire.
static Term after_forward(Term a) {
  u64  l = term_val(a);
  Term w = term_resolve(heap_read(l + 1));
  if (term_tag(w) != TAG_UOP || term_ext(w) != UOP_ASSIGN) {
    return 0;
  }
  Term wd  = term_resolve(heap_read(term_val(w) + 0));
  Term src = term_resolve(heap_read(term_val(w) + 1));
  if (term_tag(wd) != TAG_TEN || term_tag(src) != TAG_UOP || term_ext(src) != UOP_KERNEL) {
    return 0;
  }
  u32 kid = (u32)term_val(heap_read(term_val(src) + 1));
  u32 dt  = (u32)term_val(wd);
  if (kid == 0 || kid >= KERNELS_NEXT || dt == 0 || dt >= TENS_NEXT) {
    return 0;
  }
  KernelEntry const *ke = &KERNELS[kid];
  if (!ke->stores_target || ke->stripped || ke->dispatched || ke->output_tid != dt) {
    return 0;
  }
  Term b = term_resolve(heap_read(l + 0));
  while (term_tag(b) == TAG_UOP && (term_ext(b) == UOP_ASSIGN || term_ext(b) == UOP_AFTER)) {
    b = term_resolve(heap_read(term_val(b) + 0));
  }
  u32 bt = term_tag(b) == TAG_TEN ? (u32)term_val(b) : 0;
  if (bt == 0 || bt >= TENS_NEXT || TENS[bt].backend != TENS[dt].backend
      || TENS[bt].buf_id != TENS[dt].buf_id) {
    return 0;
  }
  u32 alias = tensor_view_of(bt, TENS[bt].view);
  if (alias == 0) {
    return 0;
  }
  TENS[alias].producer_kid = kid;
  return term_new(0, TAG_TEN, TENS[bt].dtype, alias);
}

// The plain UOps materialize_forward_afters walks through and rebuilds.
static int forward_afters_through(u8 op) {
  switch (op) {
    case UOP_NEG: case UOP_RECIP: case UOP_EXP2: case UOP_LOG2: case UOP_SQRT: case UOP_SIN:
    case UOP_ADD: case UOP_MUL: case UOP_CMPLT: case UOP_CMPEQ: case UOP_POW:
    case UOP_THREEFRY: case UOP_REDUCE: case UOP_CAST: case UOP_BITCAST:
    case UOP_RESHAPE: case UOP_PERMUTE: case UOP_EXPAND: case UOP_PAD: case UOP_SHRINK:
    case UOP_FLIP:
      return 1;
    default:
      return 0;
  }
}

static Term materialize_forward_afters_rec(Term t, UOpMap *memo, u32 depth) {
  t = term_resolve(t);
  if (term_tag(t) != TAG_UOP || depth > MAT_MAX_WALK_DEPTH) {
    return t;
  }
  Term out;
  if (uop_map_get(memo, t, &out)) {
    return out;
  }
  out   = t;
  u8 op = term_ext(t);
  if (op == UOP_AFTER) {
    Term fwd = after_forward(t);
    out      = fwd != 0 ? fwd : t;
  } else if (forward_afters_through(op)) {
    u8   ar      = uop_arity(op);
    Term srcs[MAX_UOP_SRC] = {0};
    int  changed = 0;
    for (u8 i = 0; i < ar && i < MAX_UOP_SRC; i++) {
      Term old = term_resolve(heap_read(term_val(t) + i));
      srcs[i]  = materialize_forward_afters_rec(old, memo, depth + 1);
      changed |= srcs[i] != old;
    }
    if (changed) {
      out = uop_graph_rebuild_with_srcs(t, srcs);
    }
  }
  (void)uop_map_put(memo, t, out);
  return out;
}

// src with every AFTER it reads through plain UOps forwarded (after_forward),
// so a chain of view writes into one buffer, each reading the one before,
// compiles in one pass as tinygrad's does.  The nodes above a forwarded AFTER
// are rebuilt, not rewritten: one may be a write's dst too (py's x[0] += 1
// reads and writes one SHRINK), and that write stays behind the AFTER under it.
static Term materialize_forward_afters(Term src) {
  UOpMap memo = {0};
  Term   out  = materialize_forward_afters_rec(src, &memo, 0);
  uop_map_free(&memo);
  return out;
}

// Compile the src of the write at loc in place, its AFTER reads forwarded
// (materialize_forward_afters).  A src that compiles no further stays as it
// was.
static void materialize_write_src(u64 loc) {
  Term src = heap_read(loc + 1);
  Term fwd = materialize_forward_afters(src);
  Term mat = materialize_after_producer(thvm_materialize(fwd));
  if (mat != src && mat != fwd) {
    heap_set(loc + 1, mat);
    MATERIALIZE_WRITES_RESOLVED++;
  }
}

// Walk a UOp DAG for UOP_ASSIGN nodes at any depth and materialize each one's
// src in place (heap_set on cell + 1), so the surrounding emission sees a
// kernel chain producing a TEN, not a raw UOp graph.  Stops at non-UOp tags and
// at UOP_KERNEL.
static void materialize_store_target(u64 loc, u32 kids0);

// The markers that are their source's value: the gradient's DETACH and
// CONTIGUOUS_BACKWARD, and a LOAD of a graph not yet lowered.
static int op_is_marker(u32 op) {
  return op == UOP_DETACH || op == UOP_CONTIGUOUS_BACKWARD || op == UOP_LOAD;
}

static void materialize_inner_assigns_rec(Term term, u8 *visited, u64 cap) {
  if (term_tag(term) != TAG_UOP) return;
  u32 op = term_ext(term);
  if (op == UOP_KERNEL) return;
  u8 ar = op == UOP_AFTER ? 2 : uop_arity((u8)op);
  if (ar == 0) return;
  u64 loc = term_val(term);
  // Each node once (bit 0): walking a shared node once per incoming edge is
  // exponential in depth.
  if (loc < cap && (visited[loc] & 1)) return;
  if (loc < cap) visited[loc] |= 1;
  for (u8 i = 0; i < ar; i++) {
    Term child = heap_read(loc + i);
    if (term_tag(child) != TAG_UOP) continue;
    if (term_ext(child) == UOP_ASSIGN) {
      u64  cloc     = term_val(child);
      // Each ASSIGN once per kind of parent (bit 1, bit 2 under an AFTER): one
      // read through several views would compile its src once per view, again
      // exponential in a chain of pending writes.
      u8 bit = op == UOP_AFTER ? 4 : 2;
      if (!(cloc < cap && (visited[cloc] & bit))) {
        if (cloc < cap) visited[cloc] |= bit;
        if (op == UOP_AFTER) {
          materialize_after_dst(cloc);
          materialize_inner_assigns_rec(heap_read(cloc + 0), visited, cap);
        }
        u32 kids0 = KERNELS_NEXT;
        materialize_write_src(cloc);
        if (op != UOP_AFTER) {
          materialize_dst_chain(cloc);
        }
        materialize_store_target(cloc, kids0);
      }
      // A value read of a compiled write reads its src kernel's output
      // (materialize_write_forward).  An AFTER's dependency is no read, and a
      // movement, BITCAST, DETACH or CONTIGUOUS_BACKWARD may lead to a write's target, as
      // tinygrad's assign walks down to the storage it writes (tensor.py:
      // 259-262): forwarding there would retarget that write.
      if (op != UOP_AFTER && !op_is_view_movement((u8)op) && op != UOP_PAD
          && op != UOP_BITCAST && !op_is_marker(op)) {
        Term fwd = materialize_write_forward(cloc);
        if (fwd != 0) {
          heap_set(loc + i, fwd);
          MATERIALIZE_WRITES_RESOLVED++;
        }
      }
    } else {
      materialize_inner_assigns_rec(child, visited, cap);
    }
  }
}

// A walk entered from inside another one (thvm_materialize of a write's src or
// dst) shares its marks.  Materialize fires nothing, so a node the outer walk
// handled is handled the same way again; a fresh set per entry re-walks the
// pending writes below once per path to them, exponential in a chain of view
// writes into one buffer (py's x[0] += 1 repeated).
static u8  *INNER_ASSIGNS_VISITED     = NULL;
static u64  INNER_ASSIGNS_VISITED_CAP = 0;

static void materialize_inner_assigns(Term term) {
  if (term_tag(term) != TAG_UOP) return;
  if (INNER_ASSIGNS_VISITED != NULL) {
    materialize_inner_assigns_rec(term, INNER_ASSIGNS_VISITED, INNER_ASSIGNS_VISITED_CAP);
    return;
  }
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) return;  // OOM: skip (re-entries stay idempotent)
  INNER_ASSIGNS_VISITED     = visited;
  INNER_ASSIGNS_VISITED_CAP = cap;
  materialize_inner_assigns_rec(term, visited, cap);
  INNER_ASSIGNS_VISITED     = NULL;
  INNER_ASSIGNS_VISITED_CAP = 0;
  free(visited);
}

// Replace every UOP_COPY child with what materialize_copy returns (usually a
// TAG_TEN), before bufferize_classify, so the classifier and the emitter see a
// plain external input wherever a weight was wrapped in a COPY.  tinygrad's
// COPY likewise becomes a buffer the kernel reads (engine/realize.py
// exec_copy).
static void materialize_inner_copies_rec(Term term, u8 *visited, u64 cap) {
  if (term_tag(term) != TAG_UOP) return;
  u32 op = term_ext(term);
  if (op == UOP_KERNEL) return;
  u8 ar = uop_arity((u8)op);
  if (ar == 0) return;
  u64 loc = term_val(term);
  if (loc < cap && visited[loc]) return;
  if (loc < cap) visited[loc] = 1;
  for (u8 i = 0; i < ar; i++) {
    Term child = heap_read(loc + i);
    if (term_tag(child) != TAG_UOP) continue;
    if (term_ext(child) == UOP_COPY) {
      Term ten = materialize_copy(child);
      if (ten != child) heap_set(loc + i, ten);
    } else {
      materialize_inner_copies_rec(child, visited, cap);
    }
  }
}

static void materialize_inner_copies(Term term) {
  if (term_tag(term) != TAG_UOP) return;
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) return;  // OOM: skip (re-entries stay idempotent)
  materialize_inner_copies_rec(term, visited, cap);
  free(visited);
}

// The bare STAGEs the open realize lowered, each with the TEN that holds its
// value: tinygrad's STAGE is one node, so it is one buffer however many
// parents reach it, and after the realize every live tensor reads that buffer
// (its becomes_map; py's _becomes reads the pairs, thvm_stage_lowered).
// Reset at each outermost realize: a STAGE is hash-consed, and the same one
// built after a write into what it reads must compute again, as tinygrad's
// does once the earlier one became a buffer.  A collection moves the STAGEs
// with the heap (gc_evacuate_side_tables).
static Term *STAGE_DONE_FROM = NULL;
static Term *STAGE_DONE_TO   = NULL;
static u32   STAGE_DONE_LEN  = 0;
static u32   STAGE_DONE_CAP  = 0;

static void stage_done_reset(void) {
  STAGE_DONE_LEN = 0;
}

static Term stage_done_lookup(Term t) {
  for (u32 i = 0; i < STAGE_DONE_LEN; i++) {
    if (term_val(STAGE_DONE_FROM[i]) == term_val(t)) {
      return STAGE_DONE_TO[i];
    }
  }
  return 0;
}

static void stage_done_add(Term t, Term ten) {
  if (STAGE_DONE_LEN == STAGE_DONE_CAP) {
    u32 cap = STAGE_DONE_CAP != 0 ? 2 * STAGE_DONE_CAP : 64;
    STAGE_DONE_FROM = (Term *)realloc(STAGE_DONE_FROM, (size_t)cap * sizeof(Term));
    STAGE_DONE_TO   = (Term *)realloc(STAGE_DONE_TO, (size_t)cap * sizeof(Term));
    if (STAGE_DONE_FROM == NULL || STAGE_DONE_TO == NULL) {
      thvm_fatal("materialize: out of memory for the lowered STAGEs");
    }
    STAGE_DONE_CAP = cap;
  }
  STAGE_DONE_FROM[STAGE_DONE_LEN] = t;
  STAGE_DONE_TO[STAGE_DONE_LEN]   = ten;
  STAGE_DONE_LEN++;
}

// The STAGEs the last realize lowered (from) with the TEN each reads as (to),
// those whose kernel ran and whose buffer outlived the realize; the count, at
// most cap.
fn u32 thvm_stage_lowered(Term *from, Term *to, u32 cap) {
  u32 n = 0;
  for (u32 i = 0; i < STAGE_DONE_LEN && n < cap; i++) {
    u32 tid = (u32)term_val(STAGE_DONE_TO[i]);
    if (tid == 0 || tid >= TENS_NEXT) {
      continue;
    }
    u32      kid = TENS[tid].producer_kid;
    Backend *b   = TENS[tid].backend;
    u32      buf = TENS[tid].buf_id;
    if (kid != 0 && kid < KERNELS_NEXT && !KERNELS[kid].dispatched) {
      continue;
    }
    if (b == NULL || buf == 0 || (b->buf_refcount != NULL && b->buf_refcount(buf) == 0)) {
      continue;
    }
    from[n] = STAGE_DONE_FROM[i];
    to[n++] = STAGE_DONE_TO[i];
  }
  return n;
}

// tinygrad's bare STAGE, py's contiguous() (uop_bufferize_new with no ranges):
// src in a buffer of its own (schedule/prepare.py:226-231).  A src that has
// storage already, a whole buffer, a pending write into one (an ASSIGN or an
// AFTER) or a COPY, is its own; anything else compiles as its own kernel, the
// anonymous store, whose output the readers take.  At the root that is the
// kernel itself, which wnf fires; inside a graph its output TEN, whose
// producer_kid fires it before any reader.  Each STAGE lowers once per
// realize (stage_done_lookup).
static Term materialize_stage(Term t, int inner) {
  Term done = stage_done_lookup(t);
  if (done != 0) {
    return inner ? done : materialize_after_producer(done);
  }
  Term src = term_resolve(heap_read(term_val(t) + 0));
  if (term_tag(src) == TAG_TEN) {
    u32 tid = (u32)term_val(src);
    if (tid != 0 && tid < TENS_NEXT && TENS[tid].producer_kid == 0) {
      TenDesc const *td = &TENS[tid];
      int whole = td->nviews == 0 && td->view.contiguous && td->view.offset == 0;
      if (whole) {
        return src;
      }
      Term g = materialize_root_alias(src, 1);
      if (g != src) {
        stage_done_add(t, g);
      }
      return g;
    }
    return inner ? src : materialize_after_producer(src);
  }
  if (term_tag(src) == TAG_UOP) {
    u32 op = term_ext(src);
    if (op == UOP_BUFFERIZE && uop_bufferize_n_ranges(src) == 0) {
      Term r = materialize_stage(src, 1);
      if (term_tag(r) != TAG_TEN) {
        return r;
      }
      stage_done_add(t, r);
      return inner ? r : materialize_after_producer(r);
    }
    if (op == UOP_ASSIGN || op == UOP_AFTER || op == UOP_COPY) {
      return inner ? src : thvm_materialize(src);
    }
  }
  Term mat = thvm_materialize(src);
  // A root view of a kernel output comes back as AFTER(view, KERNEL); inside a
  // graph the view is enough, as the reading kernel fires the producer.
  if (inner && term_tag(mat) == TAG_UOP && term_ext(mat) == UOP_AFTER
      && term_tag(heap_read(term_val(mat) + 0)) == TAG_TEN) {
    mat = heap_read(term_val(mat) + 0);
  }
  if (term_tag(mat) == TAG_UOP && term_ext(mat) == UOP_KERNEL) {
    Term out = heap_read(term_val(mat) + 0);
    stage_done_add(t, out);
    return inner ? out : mat;
  }
  if (term_tag(mat) == TAG_TEN) {
    stage_done_add(t, mat);
  }
  return mat;
}

// Lower every bare STAGE under term (materialize_stage) before the writes and
// copies it may stand over are resolved.
static void materialize_inner_stages_rec(Term term, u8 *visited, u64 cap) {
  if (term_tag(term) != TAG_UOP) return;
  u32 op = term_ext(term);
  if (op == UOP_KERNEL) return;
  u8 ar = op == UOP_AFTER ? 2 : uop_arity((u8)op);
  if (ar == 0) return;
  u64 loc = term_val(term);
  if (loc < cap && visited[loc]) return;
  if (loc < cap) visited[loc] = 1;
  for (u8 i = 0; i < ar; i++) {
    Term child = heap_read(loc + i);
    if (term_tag(child) != TAG_UOP) continue;
    if (term_ext(child) == UOP_BUFFERIZE && uop_bufferize_n_ranges(child) == 0) {
      Term r = materialize_stage(child, 1);
      if (r != child) {
        heap_set(loc + i, r);
        MATERIALIZE_WRITES_RESOLVED++;
      }
      materialize_inner_stages_rec(r, visited, cap);
    } else {
      materialize_inner_stages_rec(child, visited, cap);
    }
  }
}

static void materialize_inner_stages(Term term) {
  if (term_tag(term) != TAG_UOP) return;
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) thvm_fatal("materialize: out of memory for the stage walk");
  materialize_inner_stages_rec(term, visited, cap);
  free(visited);
}

// The sources of the elementwise `node` broadcast to its shape, in place, by
// tinygrad's _broadcast_shape (uop/ops.py:80-88).  Its range walk reads a source
// that is broadcast at index 0 (broadcast_rngs, schedule/indexing.py:62-67);
// here an explicit EXPAND says so to every pass.  A constant is read at no
// index, and a source of unknown shape (a VAR no lambda has bound) stays.
static void materialize_broadcast_srcs(Term node) {
  u64   loc = term_val(node);
  u32   n   = uop_arity((u8)term_ext(node));
  Shape shape[MAX_UOP_SRC], out = {0};
  u8    known[MAX_UOP_SRC] = {0};
  for (u32 i = 0; i < n; i++) {
    Term src = term_resolve(heap_read(loc + i));
    if (term_tag(src) == TAG_UOP && (term_ext(src) == UOP_CONST || term_ext(src) == UOP_DEFINE_VAR)) {
      continue;
    }
    known[i] = (u8)term_shape_in(src, 0, &shape[i]);
    Shape acc = out;
    if (known[i] && !shape_broadcast2(&acc, &shape[i], &out)) {
      thvm_fatal("materialize: the shapes of an elementwise node do not broadcast");
    }
  }
  for (u32 i = 0; i < n; i++) {
    if (!known[i]) {
      continue;
    }
    u32 padded[MAX_DIM];
    u32 lead = out.ndim - shape[i].ndim;
    for (u32 d = 0; d < out.ndim; d++) {
      padded[d] = d < lead ? 1 : shape[i].dims[d - lead];
    }
    Term src = heap_read(loc + i);
    Term to  = uop_broadcast_to(src, shape[i].ndim, padded, out.ndim, out.dims);
    if (to != src) {
      heap_set(loc + i, to);
    }
  }
}

// Set by the early rewrites when the graph holds a packed int4 / uint4 value,
// which lower_packed then turns into bytes.
static int MATERIALIZE_HOLDS_PACKED = 0;

// 1 iff `t` is a leaf or a CAST of packed dtype, one of which is under every
// packed value.
static int term_names_packed(Term t) {
  u32 dt = 0;
  if (term_tag(t) == TAG_UOP) {
    u32 op = term_ext(t);
    if (op != UOP_CONST && op != UOP_CAST && op != UOP_BITCAST) {
      return 0;
    }
  } else if (term_tag(t) != TAG_TEN) {
    return 0;
  }
  return term_dtype_in(t, 0, &dt) && dtype_is_packed(dt);
}

// The graph the scheduler reads, rewritten in place across the UOp DAG once
// each realize: a marker is its source, chains included, since the backward was
// built before materialize (tinygrad's earliest_rewrites,
// schedule/prepare.py:206-207), and an elementwise node's sources get its shape.
static Term materialize_early_rewrites_rec(Term term, u8 *visited, u64 cap) {
  term = term_resolve(term);
  while (term_tag(term) == TAG_UOP && op_is_marker(term_ext(term))) {
    term = term_resolve(heap_read(term_val(term) + 0));
  }
  MATERIALIZE_HOLDS_PACKED |= term_names_packed(term);
  if (term_tag(term) != TAG_UOP) return term;
  u32 op = term_ext(term);
  if (op == UOP_KERNEL) return term;
  u64 loc = term_val(term);
  // Each node once, as in materialize_subst_cached_rec: walking a shared node
  // once per incoming edge is exponential in depth, and its children are
  // already rewritten.
  if (loc < cap && visited[loc]) return term;
  if (loc < cap) visited[loc] = 1;
  u8 ar = uop_arity((u8)op);
  for (u8 i = 0; i < ar; i++) {
    Term child = heap_read(loc + i);
    Term done  = materialize_early_rewrites_rec(child, visited, cap);
    if (done != term_resolve(child)) heap_set(loc + i, done);
  }
  if (uop_is_binary_elementwise((u8)op) || uop_is_ternary_elementwise((u8)op)) {
    materialize_broadcast_srcs(term);
  }
  return term;
}

static Term materialize_early_rewrites(Term term) {
  u64 cap = HEAP_NEXT > 0 ? HEAP_NEXT : 1;
  u8 *visited = (u8 *)calloc(cap, 1);
  if (visited == NULL) thvm_fatal("materialize: out of memory for the early rewrites");
  Term r = materialize_early_rewrites_rec(term, visited, cap);
  free(visited);
  return r;
}

static int ten_is_plain(TenDesc const *d) {
  return d->view.contiguous && d->view.offset == 0 && d->nviews == 0;
}

// 1 if a store can compose d's view into its address, as a load composes an
// alias's (ru_compose_one_view): one view of the buffer, a fixed layout with no
// negative or broadcast stride, and not a KV-cache append, whose row the JIT
// re-resolves at each replay (TenDesc.assign_kvar_id).
static int ten_stores_through(TenDesc const *d) {
  if (d->nviews != 0 || d->assign_kvar_id != 0 || d->view.offset < 0
      || dtype_is_packed(d->dtype)) {
    return 0;
  }
  for (u32 i = 0; i < d->view.shape.ndim; i++) {
    if ((d->view.strides[i] <= 0 && d->view.shape.dims[i] != 1)
        || kvar_extent_is_var(d->view.shape.dims[i])) {
      return 0;
    }
  }
  return 1;
}

static int view_same(View const *a, View const *b) {
  if (a->offset != b->offset || a->shape.ndim != b->shape.ndim) {
    return 0;
  }
  for (u32 i = 0; i < a->shape.ndim; i++) {
    if (a->shape.dims[i] != b->shape.dims[i] || a->strides[i] != b->strides[i]) {
      return 0;
    }
  }
  return 1;
}

// 1 iff address a is b once each IWHERE(c, x, INVALID) in it reads as x: a pad
// gates its read's address, which is b where the gate holds and reads nothing
// elsewhere.  An IADD or IMUL may hold its operands in either order (a store
// address composed after the lift's passes, a load's built before them).
// `budget` bounds the steps; running out answers 0.
static int addr_same_ungated(Term a, Term b, u32 *budget) {
  if (a == b) {
    return 1;
  }
  if (*budget == 0 || term_tag(a) != TAG_UOP || term_tag(b) != TAG_UOP) {
    return 0;
  }
  (*budget)--;
  u64 al = term_val(a), bl = term_val(b);
  u32 op = term_ext(a);
  if (op == UOP_IWHERE) {
    Term e = heap_read(al + 2);
    if (term_tag(e) == TAG_UOP && term_ext(e) == UOP_INVALID) {
      return addr_same_ungated(heap_read(al + 1), b, budget);
    }
  }
  if (op != term_ext(b)) {
    return 0;
  }
  u8  ar   = uop_arity((u8)op);
  int same = ar > 0;
  for (u8 i = 0; i < ar && same; i++) {
    same = addr_same_ungated(heap_read(al + i), heap_read(bl + i), budget);
  }
  if (!same && (op == UOP_IADD || op == UOP_IMUL)) {
    same = addr_same_ungated(heap_read(al + 0), heap_read(bl + 1), budget)
        && addr_same_ungated(heap_read(al + 1), heap_read(bl + 0), budget);
  }
  return same;
}

// 1 when kernel `ke`, storing into dd's buffer at `addr`, reads that buffer only
// where it stores: through dd's own view of it at that address and outside any
// REDUCE, so each element is read once, before its own write.  tinygrad keeps
// such a value unbuffered (schedule/indexing.py:34-36 realizes a store's src that
// reads its target, rangeify drops that buffer when nothing reduces) and buffers
// one that reads it permuted, flipped or shrunk (schedule/prepare.py:94-101).  A
// store `through` a view of the buffer takes no REDUCE at all: BLAS and the tile
// kernels lay out a matmul's output themselves.
static int store_target_reads_in_place(KernelEntry const *ke, TenDesc const *dd, Term addr,
                                       int through) {
  u32 n   = ke->n_inputs;
  u8 *hit = (u8 *)calloc(n ? n : 1, 1);
  if (hit == NULL) {
    return 0;
  }
  int any = 0, ok = 1;
  for (u32 i = 0; i < n && ok; i++) {
    u32 tid = ke->input_tids[i];
    if (tid == 0 || tid >= TENS_NEXT) {
      ok = 0;
      break;
    }
    TenDesc const *sd = &TENS[tid];
    if (sd->backend == dd->backend && sd->buf_id == dd->buf_id) {
      hit[i] = 1;
      any    = 1;
      // The load must address the buffer as the store does, not a view of it
      // that the dispatch adds to the pointer or gathers.
      ok     = ten_is_plain(sd) || ke->input_chain_composed[i];
    }
  }
  if (!ok || (!any && !through) || (any && ke->no_opts)) {
    free(hit);
    return ok && !any;
  }
  Term    root = ke->cached_lift.store_root;
  UOpWalk w    = {0};
  uop_walk_push(&w, heap_read(term_val(root) + 2));
  for (Term t = uop_walk_pop(&w); t != 0 && ok; t = uop_walk_pop(&w)) {
    u32 op  = term_ext(t);
    u64 loc = term_val(t);
    switch (op) {
      case UOP_REDUCE: {
        ok = 0;
        continue;
      }
      case UOP_BUFFER: {
        // dst's storage reached other than as a load's buffer.
        u32 inst = uop_buffer_inst_get(t);
        ok = !(inst >= 1 && inst - 1 < n && hit[inst - 1]);
        continue;
      }
      case UOP_INDEX_E: {
        u32 inst = uop_buffer_inst_get(heap_read(loc + 0));
        if (inst >= 1 && inst - 1 < n && hit[inst - 1]) {
          u32 budget = 4096;
          ok = addr_same_ungated(heap_read(loc + 1), addr, &budget);
          uop_walk_push(&w, heap_read(loc + 1));
          continue;
        }
        break;
      }
      default: {
        break;
      }
    }
    u8 ar = op == UOP_AFTER ? 2 : uop_arity((u8)op);
    for (u8 i = 0; i < ar; i++) {
      uop_walk_push(&w, heap_read(loc + i));
    }
  }
  uop_walk_free(&w);
  free(hit);
  return ok;
}

static int autotune_env_enabled(void);

// tinygrad stores an assign's value into its target, a STORE into the target's
// buffer (schedule/prepare.py:243-244 gives the value a buffer of its own only on
// a store hazard).  Here the kernel ASSIGN(dst, src)'s src just compiled to
// writes dst's buffer, so interact_assign copies nothing: the src's own root
// kernel (emitted at or after kids0), whose output no other reader takes, of
// dst's dtype, shape and device, whose single STORE writes every element
// (uop_dag_store_full_bytes) and which reads dst in place
// (store_target_reads_in_place), into a dst whose producer has run.  A dst that
// is a view of its buffer (a slice's alias, materialize_after_dst) takes the
// store through it: its view composes into the STORE's address, as a load's
// does (ru_compose_one_view), where the backend's every path writes at that
// address; Metal's per-op fallback writes its output contiguously.  Not under
// a capture, whose replay copies a recorded assign instead, nor under BEAM,
// which benches a kernel on its live buffers.
// The tensor a write into dst stores to (store_target_dst), where dst may also
// be a view of writes into one buffer still to land (py's x[0] += 1 on a
// pending x, AFTER(x, ASSIGN(x[0], x[0] + 1))): an alias of the buffer through
// the view, made here (*made).
static Term store_target_view_dst(Term dst, u32 *after, u32 *made) {
  *made = 0;
  dst   = term_resolve(dst);
  if (term_tag(dst) != TAG_UOP || !op_is_view_movement(term_ext(dst))) {
    return store_target_dst(dst, after);
  }
  Term b = dst;
  while (term_tag(b) == TAG_UOP && op_is_view_movement(term_ext(b))) {
    b = term_resolve(heap_read(term_val(b) + 0));
  }
  if (term_tag(b) != TAG_UOP || (term_ext(b) != UOP_ASSIGN && term_ext(b) != UOP_AFTER)) {
    return 0;
  }
  View v;
  Term base = store_target_dst(b, after);
  if (base == 0 || !view_store_fits(dst, b, &v)) {
    return 0;
  }
  *made = tensor_view_of((u32)term_val(base), v);
  return *made != 0 ? term_new(0, TAG_TEN, TENS[*made].dtype, *made) : 0;
}

static int store_target_take(u64 loc, u32 kids0, Term dst, u32 after);

static void materialize_store_target(u64 loc, u32 kids0) {
  if (materialized_loc_scope_depth() == 0 || jit_is_capturing() || autotune_env_enabled()) {
    return;
  }
  Term src = term_resolve(heap_read(loc + 1));
  if (term_tag(src) != TAG_UOP || term_ext(src) != UOP_KERNEL
      || (u32)term_val(heap_read(term_val(src) + 1)) < kids0) {
    return;
  }
  u32  after = 0, made = 0;
  Term dst   = store_target_view_dst(heap_read(loc + 0), &after, &made);
  if (dst == 0 || !store_target_take(loc, kids0, dst, after)) {
    if (made != 0) {
      tensor_release(made);
    }
    return;
  }
  if (made != 0) {
    heap_set(loc + 0, dst);
    MATERIALIZE_WRITES_RESOLVED++;
  }
}

// The checks and the rewrite of materialize_store_target, dst resolved: 1 when
// the src kernel now stores into dst.
static int store_target_take(u64 loc, u32 kids0, Term dst, u32 after) {
  Term src  = term_resolve(heap_read(loc + 1));
  u64  kloc = term_val(src);
  Term out  = heap_read(kloc + 0);
  u32  kid  = (u32)term_val(heap_read(kloc + 1));
  u32  dt   = (u32)term_val(dst);
  if (term_tag(out) != TAG_TEN || kid < kids0 || kid >= KERNELS_NEXT || dt == 0 || dt >= TENS_NEXT) {
    return 0;
  }
  u32          ot = (u32)term_val(out);
  KernelEntry *ke = &KERNELS[kid];
  if (ot == dt || ot != ke->output_tid || ke->dispatched || ke->stripped || ke->post_write != 0
      || kernel_is_custom(ke) || (after != 0 && !kernel_feeds(after, kid))) {
    return 0;
  }
  TenDesc *dd      = &TENS[dt];
  TenDesc *od      = &TENS[ot];
  u32      dpk     = dd->producer_kid;
  Term     root    = ke->cached_lift.store_root;
  int      through = !ten_is_plain(dd);
  if (through
      && (!ten_stores_through(dd) || dd->backend == &METAL_BACKEND || ke->no_opts
          || term_tag(root) != TAG_UOP || term_ext(root) != UOP_STORE
          || ke->cached_lift_init_root != root)) {
    return 0;
  }
  if (dd->backend == NULL || dd->backend != od->backend || dd->buf_id == 0
      || !ten_is_plain(od) || dd->dtype != od->dtype
      || od->refcount != 1 || od->view.shape.ndim != dd->view.shape.ndim
      || (dpk != 0 && dpk < KERNELS_NEXT && !KERNELS[dpk].dispatched)) {
    return 0;
  }
  for (u32 d = 0; d < dd->view.shape.ndim; d++) {
    if (od->view.shape.dims[d] != dd->view.shape.dims[d]) {
      return 0;
    }
  }
  if (uop_dag_store_full_bytes(root) != dtype_storage_bytes(dd->dtype, (u64)dd->view.numel)) {
    return 0;
  }
  // A value a sibling sub-pass reads, or a contiguous() py reads as its
  // buffer; not one the sibling reaches only through this write, whose reads
  // read dst once the kernel ran (materialize_write_forward).
  u64 bloc = term_val(ke->source_uop);
  if ((xpass_is_shared(bloc) && !xpass_only_parent(bloc, loc)) || xpass_is_held(bloc)) {
    return 0;
  }
  for (u32 i = 0; i < STAGE_DONE_LEN; i++) {
    if ((u32)term_val(STAGE_DONE_TO[i]) == ot) {
      return 0;
    }
  }
  Term addr = heap_read(term_val(root) + 1);
  if (through) {
    addr = ru_compose_one_view(addr, &dd->view);
  }
  if (!store_target_reads_in_place(ke, dd, addr, through)) {
    return 0;
  }
  if (through) {
    root = uop_store(heap_read(term_val(root) + 0), addr, heap_read(term_val(root) + 2));
    ke->cached_lift.store_root = root;
    ke->cached_lift_init_root  = root;
  }
  ke->output_tid    = dt;
  ke->stores_target = 1;
  od->producer_kid  = 0;
  heap_set(kloc + 0, term_new(0, TAG_TEN, dd->dtype, dt));
  // The memo would hand a later root the output the kernel no longer writes.
  materialized_loc_forget(bloc, ot);
  return 1;
}

// What the packed `term` reads as once `mat`, its materialized storage
// (lower_packed), ran: the storage under term's own dtype and shape.  term
// itself when the storage did not compile.
static Term materialize_packed_root(Term term, Term mat) {
  u32   dt    = 0;
  Shape shape = {0};
  term_dtype_in(term, 0, &dt);
  if (!dtype_is_packed(dt)) {
    return mat;
  }
  Term out = mat;
  if (term_tag(mat) == TAG_UOP && (term_ext(mat) == UOP_KERNEL || term_ext(mat) == UOP_AFTER)) {
    out = heap_read(term_val(mat) + 0);
  }
  if (term_tag(out) != TAG_TEN || !term_shape_in(term, 0, &shape)) {
    return term;
  }
  u32 tid = tensor_view_of((u32)term_val(out), view_create(shape));
  TENS[tid].dtype = dt;
  return materialize_after_producer(term_new(0, TAG_TEN, dt, tid));
}

fn Term thvm_materialize(Term term) {
  MATERIALIZE_HOLDS_PACKED = 0;
  term = materialize_early_rewrites(term);
  int holds_packed = MATERIALIZE_HOLDS_PACKED;
  HOT_MATERIALIZE_CALLS++;
  wnf_stuck_drop();
  // A REF to an atom def (a TEN, a NUM, another REF) stands for it.  Any other
  // def is a book node, compiled when wnf unfolds it: its cells index
  // BOOK_HEAP, and a book template is never rewritten in place.  The cap stops
  // a cycle of REF aliases.
  for (int hops = 0; hops < 8; hops++) {
    Term resolved = term_resolve(term);
    if (term_tag(resolved) == TAG_REF) {
      u32 name = term_ext(resolved);
      Term book = (name < DEFS_CAP) ? DEFS[name] : 0;
      if (book == 0 || term_cells(book, BOOK_HEAP) != 0) {
        term = resolved;
        break;
      }
      term = book;
      continue;
    }
    if (resolved == term) break;
    term = resolved;
  }

  // TAG_CTR (a multi-target grad bundle): materialize each child as its own
  // sub-pass and rebuild the CTR.  The children are UOp graphs or TAG_TENs wnf
  // already reduced.
  if (term_tag(term) == TAG_CTR) {
    u32   n        = term_ctr_n(term);
    Term *children = (Term *)malloc((n ? n : 1) * sizeof(Term));
    if (children == NULL) thvm_fatal("materialize: out of memory for a bundle's roots");
    u32 saved_root = MATERIALIZE_CURRENT_ROOT;
    for (u32 i = 0; i < n; i++) {
      MATERIALIZE_CURRENT_ROOT = i;
      children[i] = thvm_materialize(term_ctr_at(term, i));
    }
    MATERIALIZE_CURRENT_ROOT = saved_root;
    mem_plan_drain(1);
    MEM_PLAN_LEN = 0;
    Term bundle = term_new_ctr(term_ext(term), children, n);
    free(children);
    return bundle;
  }
  // Compound IC nodes (APP, LAM, SUP, DUP, OP2, MAT, ALO): materialize the
  // children in place (heap_set on the original cell), so one TMaterialize of a
  // whole recursive training term (TPri[loss, ASSIGN(...)], a TLam loop
  // wrapper) compiles every embedded UOp graph while wnf still drives the
  // structure.  Atoms are leaves.
  {
    u8 t = term_tag(term);
    u32 ar = 0;
    switch (t) {
      case TAG_APP: case TAG_SUP: case TAG_OP2: case TAG_MAT:
      case TAG_ALO:
        ar = 2; break;
      case TAG_LAM: case TAG_DUP:
        ar = 1; break;
      default: ar = 0; break;
    }
    if (ar > 0) {
      u64 loc = term_val(term);
      for (u32 i = 0; i < ar; i++) {
        Term child = heap_read(loc + i);
        Term child_mat = thvm_materialize(child);
        if (child_mat != child) heap_set(loc + i, child_mat);
      }
      return term;
    }
  }
  if (term_tag(term) != TAG_UOP)        return term;
  if (term_ext(term) == UOP_KERNEL)     return term;

  // A UOp an earlier sub-pass, or a realize in the same JIT span, already
  // emitted returns its output as a TAG_TEN (see MATERIALIZED_LOC_TABLE).  Only
  // inside a realize: tests that call thvm_materialize directly take the
  // unsubstituted path.
  if (materialized_loc_scope_depth() > 0) {
    u32 cached_tid = materialized_loc_lookup(term_val(term));
    if (cached_tid != 0) {
      return term_new(0, TAG_TEN, TENS[cached_tid].dtype, cached_tid);
    }
    // Substitute cached UOp descendants with TAG_TEN leaves first, so
    // bufferize_classify sees an external tensor wherever an earlier pass
    // produced one instead of re-emitting its kernel.
    materialize_subst_cached_inplace(term);
  }
  // A marker the resolve loop above uncovered.
  if (op_is_marker(term_ext(term))) {
    return thvm_materialize(heap_read(term_val(term) + 0));
  }
  // A bare BUFFERIZE: tinygrad's STAGE, py's contiguous() (materialize_stage).
  if (term_ext(term) == UOP_BUFFERIZE && uop_bufferize_n_ranges(term) == 0) {
    return materialize_stage(term, 0);
  }
  // UOP_COPY: a lazy device transfer (materialize_copy).
  if (term_ext(term) == UOP_COPY) {
    return materialize_copy(term);
  }
  // ASSIGN is fired by wnf (interact_assign), not a kernel: materialize its src
  // in place (heap[loc + 1]), so wnf fires the src kernels, a TEN lands there
  // and interact_assign copies it into the dst buffer.
  if (term_ext(term) == UOP_ASSIGN) {
    u64  loc        = term_val(term);
    // Two writes of one value in a row are the first (tinygrad's
    // schedule/prepare.py:246-247): the second would compile the value again,
    // its first kernel now storing into the target (materialize_store_target).
    Term prior = heap_read(loc + 0);
    if (term_tag(prior) == TAG_UOP && term_ext(prior) == UOP_ASSIGN
        && heap_read(term_val(prior) + 1) == heap_read(loc + 1)) {
      return thvm_materialize(prior);
    }
    // A KV-cache append's dst is a shrunk view of a persistent cache, which
    // interact_assign never reduces: resolve it to a TAG_TEN alias sharing the
    // cache buffer at the SHRINK's offset, where interact_assign then writes.
    // An in-place weight update's dst is already a TAG_TEN.
    Term dst_cell = heap_read(loc + 0);
    if (term_tag(dst_cell) == TAG_UOP && op_is_view_movement(term_ext(dst_cell))) {
      u32 dst_alias = view_resolve(dst_cell);
      if (dst_alias != 0) {
        heap_set(loc + 0, term_new(0, TAG_TEN, TENS[dst_alias].dtype, dst_alias));
        MATERIALIZE_WRITES_RESOLVED++;
      }
    }
    materialize_dst_chain(loc);
    u32 kids0 = KERNELS_NEXT;
    materialize_write_src(loc);
    materialize_store_target(loc, kids0);
    return term;
  }
  // AFTER is reduced by wnf too: its write fires, then it reads as its buffer.
  if (term_ext(term) == UOP_AFTER) {
    materialize_inner_stages(term);
    materialize_inner_assigns(term);
    return term;
  }
  // Materialize the src of every nested ASSIGN in place.  An ASSIGN inside an
  // outer ASSIGN's src, or deep in a compound UOp (Adam's
  // `w - lr * mAfter / denom`), would otherwise keep a raw UOp src that wnf
  // cannot reduce to a TEN, and never fire.  The STAGEs go first: one may
  // stand over a write.
  materialize_inner_stages(term);
  materialize_inner_assigns(term);
  // Resolve the UOP_COPY children before the boundary classifier runs
  // (materialize_inner_copies).
  materialize_inner_copies(term);

  if (term_ext(term) == UOP_CONST) {
    u32 tid = const_to_tendesc(term_val(term));
    return term_new(0, TAG_TEN, TENS[tid].dtype, tid);
  }

  // A movement-op root: resolve it to an alias TenDesc and gather it into a
  // contiguous copy for wnf's flat reads.
  if (op_is_view_movement(term_ext(term))) {
    u32 alias_tid = view_resolve(term);
    // A non-plain alias (strided, offset or chained) of a kernel output is not
    // gathered here: the producer fires later in wnf, so the gather would copy
    // unwritten bytes.  It takes the kernel path instead, as does any non-plain
    // alias on the CPU, a compiled copy like tinygrad's where the host gather
    // decodes each element's index.  Elsewhere an external source
    // (producer_kid 0) gathers safely; a plain contiguous alias needs no gather.
    if (alias_tid != 0) {
      TenDesc const *ad = &TENS[alias_tid];
      int plain = ad->view.contiguous && ad->view.offset == 0 && ad->nviews == 0;
      int kernel_path = !plain && (ad->producer_kid != 0
                                   || CURRENT_BACKEND == &CPU_BACKEND);
      if (!kernel_path) {
        Term alias_term = term_new(0, TAG_TEN, ad->dtype, alias_tid);
        // A plain view of a kernel output (of a STAGE, materialize_stage)
        // reads past that kernel.
        if (ad->producer_kid != 0) {
          return materialize_after_producer(alias_term);
        }
        // Under a capture, record the gather as a replayable JIT_OP_GATHER, so
        // it re-runs off the live source each step instead of baking the
        // capture step's bytes (a re-firing reduce broadcast, a KV cache an
        // append mutates).
        return materialize_root_alias(alias_term, jit_is_capturing());
      }
    }
  }

  // Packed values become bytes, and the graph over them materializes instead.  One
  // that reads a packed write still to land stays: wnf fires the write first.
  if (holds_packed) {
    Term low = lower_packed(term);
    if (low == 0) {
      return term;
    }
    if (low != term) {
      return materialize_packed_root(term, thvm_materialize(low));
    }
  }

  split_reduceop(term);
  bufferize_classify(term);
  topo_sort_boundaries(term);
  mem_plan_reset();
  // Arena offsets for the plannable boundaries (tinygrad runs
  // memory_plan_rewrite on the linear schedule before it executes,
  // schedule/__init__.py:304).
  arena_compute();
  // In the last consuming sub-pass of a CTR bundle, schedule each shared input
  // (cached by the producing sub-pass and recorded there with
  // MEM_PLAN_LAST_USE_NEVER) to be freed after its last reader here.
  xpass_shared_input_plan();
  for (u32 i = 0; i < BOUNDARY_ORDER_LEN; i++) {
    BOUNDARY_TID [i] = 0;
    BOUNDARY_TERM[i] = 0;
  }
  // All-or-nothing emission: if any boundary fails, rewind KERNELS_NEXT and
  // TENS_NEXT and return the input unchanged.  Otherwise every realize-loop
  // iteration would re-emit the boundaries that succeeded, and KERNELS_NEXT
  // would grow with the iteration count.
  u32 kernels_at_start = KERNELS_NEXT;
  u32 tens_at_start    = TENS_NEXT;
  Term sink_kernel = 0;
  for (u32 i = 0; i < BOUNDARY_ORDER_LEN; i++) {
    Term k = emit_kernel_for_boundary(i);
    if (k == 0) {
      // Free the per-kernel arrays of the kernels this attempt emitted.
      for (u32 r = kernels_at_start; r < KERNELS_NEXT; r++)
        kernel_free_arrays(&KERNELS[r]);
      KERNELS_NEXT = kernels_at_start;
      TENS_NEXT    = tens_at_start;
      // The rewind invalidates the weight-move and loc -> tid entries this
      // attempt minted: the retry re-issues their tids to other tensors.
      weight_move_purge_from(tens_at_start);
      materialized_loc_purge_from(tens_at_start);
      mem_plan_drain(0);
      // Drop the arena allocation's +1 here too (see the end of the pass).  The
      // rewound view TenDescs never decref their arena parent, so the arena
      // waits for the pool rollback, a transient leak per failed pass;
      // arena_reset clears the static pointers for the next pass.
      if (ARENA_BUF_ID != 0) {
        if (CURRENT_BACKEND == &CPU_BACKEND
            && ARENA_BUF_ID < CPU_BUFS_NEXT) {
          cpu_buf_decref(ARENA_BUF_ID);
        }
#ifdef THVM_HAS_CUDA
        else if (CURRENT_BACKEND == &CUDA_BACKEND
                 && ARENA_BUF_ID < CUDA_BUFS_NEXT) {
          cuda_buf_decref(ARENA_BUF_ID);
        }
#endif
        else if (CURRENT_BACKEND == &METAL_BACKEND) {
          thvm_metal_buf_arena_release(ARENA_BUF_ID);
        }
      }
      arena_reset();
      return term;
    }
    if (BOUNDARY_ORDER[i] == term_val(term)) sink_kernel = k;
  }
  // End of pass: pull the planner's leftover pushes back off the free-lists, so
  // the next materialize of the realize loop cannot recycle a buffer whose tid
  // the chain rule's fresh UOps still reference.
  mem_plan_drain(0);
  // Drop the +1 the arena's allocation holds: each live view holds one ref, so
  // the arena is freed when its last view is released instead of leaking until
  // shutdown.
  if (ARENA_BUF_ID != 0) {
    if (CURRENT_BACKEND == &CPU_BACKEND
        && ARENA_BUF_ID < CPU_BUFS_NEXT) {
      cpu_buf_decref(ARENA_BUF_ID);
    }
#ifdef THVM_HAS_CUDA
    else if (CURRENT_BACKEND == &CUDA_BACKEND
             && ARENA_BUF_ID < CUDA_BUFS_NEXT) {
      cuda_buf_decref(ARENA_BUF_ID);
    }
#endif
    else if (CURRENT_BACKEND == &METAL_BACKEND) {
      // Drop the ref thvm_metal_buf_arena_alloc gave the arena.  skip_freelist
      // keeps it off the recycle list, so it is freed whole once its last view
      // (each of which increfs it) is released.
      thvm_metal_buf_arena_release(ARENA_BUF_ID);
    }
  }
  ARENA_DATA   = NULL;
  ARENA_BUF_ID = 0;
#ifdef THVM_HAS_CUDA
  ARENA_DPTR   = 0;
#endif
  return sink_kernel != 0 ? sink_kernel : term;
}
