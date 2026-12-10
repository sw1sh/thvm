// schedule/realize_waves.c - order the roots of a realize_many bundle by
// their buffer read/write hazards.
//
// tinygrad's create_schedule (tinygrad/schedule/__init__.py:32-83) links
// kernels by buffer STATE.  An assign's write supersedes the state its
// target held (`writes` is keyed by the superseded state, :44).  A reader
// of a state runs after the kernels that produced it (RAW, :51-56) and
// before every kernel whose write supersedes it (WAR, :57-65), unless that
// writer is already in the reader's backward slice.  A cycle raises
// "cycle detected in assign graph" (:82).
//
// realize_many cannot order single kernels: wnf(root) fires every kernel
// and ASSIGN the root reaches, on demand and in dependency order.  So the
// edges link ROOTS.  Per root r the walk records the states r reads (a
// TAG_TEN leaf, the buffer's prior state, or an ASSIGN node, its
// post-write state, reached other than as an ASSIGN dst) and the ASSIGN
// nodes r reaches, each of which fires inside wnf(r) unless an earlier
// root fired it.  WAR j -> i when root j reads a state that an ASSIGN
// reached by root i supersedes and root j does not reach that ASSIGN (the
// backward-slice exemption).  A WAR edge puts i in a later wave than j.
// RAW edges need no barrier, because a root fires the ASSIGNs it reads on
// demand; they only order the roots inside a wave.
//
// Root edges cannot reorder a prior-state read and a write that sit under
// the SAME root; tinygrad orders those per kernel.  realize_waves_hoist (at
// the end of this file) copies such a read in an earlier root first, and
// copies the reads that close a cycle between roots.  No WAR edge enters a
// copy that holds no write but copies, so a root that reaches its node reads
// its result, not the states it reads.

// A root set is a bitset of RW_W words over the bundle's roots, kept in one
// word pool and named by its offset there, so any number of roots fits
// (tinygrad's create_schedule has no root cap).
typedef u32 RwSet;

enum { RW_EDGE_ROOT = 0, RW_EDGE_READ = 1, RW_EDGE_DST = 2 };

// A state key is an ASSIGN node's heap loc (its post-write state) or a
// buffer's prior state, tagged in the high bits.
#define RW_KEY_BUF (1ULL << 63)
#define RW_KEY_TID (1ULL << 62)

typedef struct {
  u64   key;
  RwSet readers;    // roots that read this state
  RwSet firers;     // ASSIGN states: roots that reach the ASSIGN
  u32   sup;        // ASSIGN states: 1 + index of the superseded state
  u8    sup_done;
} RwState;

typedef struct { Term t; u32 edge; } RwItem;

typedef struct { u64 loc; u8 used, copy, opaque; RwSet roots; } RwRootLoc;

// A visited-set slot: a heap loc, or a kernel id tagged RW_SEEN_KERNEL.
typedef struct { u64 key; u32 stamp; } RwSeen;   // stamp: epoch << 2 | edge bits

#define RW_SEEN_KERNEL (1ULL << 63)

static RwState  *RW_STATES     = NULL;
static u32       RW_STATES_LEN = 0;
static u32       RW_STATES_CAP = 0;
static u32      *RW_INDEX      = NULL;   // 1 + state index, 0 = empty slot
static u32       RW_INDEX_CAP  = 0;      // power of two
static RwItem   *RW_STACK      = NULL;
static u32       RW_STACK_LEN  = 0;
static u32       RW_STACK_CAP  = 0;
static RwSeen   *RW_SEEN       = NULL;
static u64       RW_SEEN_CAP   = 0;      // power of two
static u64       RW_SEEN_LEN   = 0;      // slots stamped in the current epoch
static u32       RW_EPOCH      = 0;
static u64       *RW_POOL        = NULL;
static u32        RW_POOL_LEN    = 0;    // words handed out this call
static u32        RW_POOL_CAP    = 0;
static u32        RW_W           = 0;    // words per set: (n + 63) / 64
static RwRootLoc *RW_ROOTLOC     = NULL;
static u32        RW_ROOTLOC_CAP = 0;    // power of two, >= 2 * n
static RwSet     *RW_WAR_SUCC    = NULL; // per root
static RwSet     *RW_RAW_PRED    = NULL; // per root
static u8         RW_WALK_WROTE  = 0;    // the last walk reached a write (not a copy)
static u32        RW_ROOTS_CAP   = 0;

// A new empty set into *out; 0 on OOM.  The pool may move, so a set is
// only ever addressed through its offset.
static int rw_set_new(RwSet *out) {
  if (RW_POOL_LEN + RW_W > RW_POOL_CAP) {
    u32  cap   = (RW_POOL_CAP != 0) ? RW_POOL_CAP * 2 : 4096;
    while (cap < RW_POOL_LEN + RW_W) cap *= 2;
    u64 *grown = (u64 *)realloc(RW_POOL, (size_t)cap * sizeof(u64));
    if (grown == NULL) return 0;
    RW_POOL     = grown;
    RW_POOL_CAP = cap;
  }
  *out = RW_POOL_LEN;
  memset(&RW_POOL[RW_POOL_LEN], 0, (size_t)RW_W * sizeof(u64));
  RW_POOL_LEN += RW_W;
  return 1;
}

fn void rw_set_add(RwSet s, u32 i) {
  RW_POOL[s + (i >> 6)] |= 1ULL << (i & 63);
}

fn void rw_set_del(RwSet s, u32 i) {
  RW_POOL[s + (i >> 6)] &= ~(1ULL << (i & 63));
}

fn int rw_set_has(RwSet s, u32 i) {
  return (int)((RW_POOL[s + (i >> 6)] >> (i & 63)) & 1ULL);
}

fn void rw_set_or(RwSet dst, RwSet src) {
  for (u32 x = 0; x < RW_W; x++) RW_POOL[dst + x] |= RW_POOL[src + x];
}

fn u64 rw_hash(u64 k) {
  k ^= k >> 33; k *= 0xff51afd7ed558ccdULL;
  k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL;
  k ^= k >> 33;
  return k;
}

// The visited set is a hash sized to the largest walk: a table indexed by
// heap loc would keep every page any multi-root realize touched resident.  A
// slot stamped in an older epoch counts as empty, so a new walk needs no clear.
static void rw_epoch_next(void) {
  RW_SEEN_LEN = 0;
  if (++RW_EPOCH >= (1u << 30)) {
    if (RW_SEEN != NULL) {
      memset(RW_SEEN, 0, RW_SEEN_CAP * sizeof(RwSeen));
    }
    RW_EPOCH = 1;
  }
}

static int rw_seen_grow(void) {
  u64     cap  = (RW_SEEN_CAP != 0) ? RW_SEEN_CAP * 2 : 4096;
  RwSeen *seen = (RwSeen *)calloc(cap, sizeof(RwSeen));
  if (seen == NULL) {
    return 0;
  }
  for (u64 s = 0; s < RW_SEEN_CAP; s++) {
    if ((RW_SEEN[s].stamp >> 2) != RW_EPOCH) {
      continue;
    }
    u64 h = rw_hash(RW_SEEN[s].key) & (cap - 1);
    while ((seen[h].stamp >> 2) == RW_EPOCH) {
      h = (h + 1) & (cap - 1);
    }
    seen[h] = RW_SEEN[s];
  }
  free(RW_SEEN);
  RW_SEEN     = seen;
  RW_SEEN_CAP = cap;
  return 1;
}

// 1 the first time `key` gets edge bit `bit` in the current epoch, 0 when
// it already has it, -1 on OOM.
fn int rw_mark(u64 key, u32 bit) {
  if ((RW_SEEN_LEN + 1) * 2 > RW_SEEN_CAP && !rw_seen_grow()) {
    return -1;
  }
  u64 mask = RW_SEEN_CAP - 1;
  u64 h    = rw_hash(key) & mask;
  while ((RW_SEEN[h].stamp >> 2) == RW_EPOCH) {
    if (RW_SEEN[h].key == key) {
      if (RW_SEEN[h].stamp & bit) {
        return 0;
      }
      RW_SEEN[h].stamp |= bit;
      return 1;
    }
    h = (h + 1) & mask;
  }
  RW_SEEN[h].key   = key;
  RW_SEEN[h].stamp = (RW_EPOCH << 2) | bit;
  RW_SEEN_LEN++;
  return 1;
}

// rw_mark for a heap node reached through an edge of this kind.  READ and
// ROOT share a bit; a DST reach is separate because a view reached as an
// ASSIGN dst passes the dst role down.
fn int rw_first_visit(u64 loc, u32 edge) {
  return rw_mark(loc, (edge == RW_EDGE_DST) ? 2u : 1u);
}

// rw_mark for a kernel; 0 for an id that names no kernel.
fn int rw_first_kernel(u32 kid) {
  if (kid == 0 || kid >= KERNELS_NEXT) {
    return 0;
  }
  return rw_mark(RW_SEEN_KERNEL | kid, 1u);
}

static int rw_push(Term t, u32 edge) {
  if (RW_STACK_LEN == RW_STACK_CAP) {
    u32 cap = (RW_STACK_CAP != 0) ? RW_STACK_CAP * 2 : 1024;
    RwItem *grown = (RwItem *)realloc(RW_STACK, (size_t)cap * sizeof(RwItem));
    if (grown == NULL) return 0;
    RW_STACK     = grown;
    RW_STACK_CAP = cap;
  }
  RW_STACK[RW_STACK_LEN].t    = t;
  RW_STACK[RW_STACK_LEN].edge = edge;
  RW_STACK_LEN++;
  return 1;
}

// Follow substituted VARs and fired DUP projections without forcing ALOs:
// the walk runs before materialize and must not mutate the heap.
static Term rw_resolve(Term t) {
  for (int hops = 0; hops < 256; hops++) {
    u8 tag = term_tag(t);
    if (tag != TAG_VAR && tag != TAG_DP0 && tag != TAG_DP1) return t;
    Term cell = heap_read(term_val(t));
    if (!term_sub_get(cell)) return t;
    t = term_sub_set(cell, 0);
  }
  return t;
}

// Tags whose term_val is a heap loc the walk descends into.
static int rw_is_node(u8 tag) {
  switch (tag) {
    case TAG_UOP: case TAG_DP0: case TAG_DP1: case TAG_LAM: case TAG_DUP:
    case TAG_APP: case TAG_SUP: case TAG_OP2: case TAG_MAT: case TAG_CTR:
      return 1;
    default:
      return 0;
  }
}

static u64 rw_base_key(u32 tid) {
  TenDesc const *d = &TENS[tid];
  if (d->buf_id == 0) return RW_KEY_TID | tid;
  u64 backend_id = (d->backend != NULL) ? d->backend->id : 0;
  return RW_KEY_BUF | (backend_id << 32) | d->buf_id;
}

static int rw_index_grow(void) {
  u32 cap = (RW_INDEX_CAP != 0) ? RW_INDEX_CAP * 2 : 1024;
  u32 *index = (u32 *)calloc(cap, sizeof(u32));
  if (index == NULL) return 0;
  for (u32 s = 0; s < RW_STATES_LEN; s++) {
    u32 h = (u32)rw_hash(RW_STATES[s].key) & (cap - 1);
    while (index[h] != 0) h = (h + 1) & (cap - 1);
    index[h] = s + 1;
  }
  free(RW_INDEX);
  RW_INDEX     = index;
  RW_INDEX_CAP = cap;
  return 1;
}

// 1 + the index of the state for `key` (inserted if new), 0 on OOM.
static u32 rw_state(u64 key) {
  if ((RW_STATES_LEN + 1) * 2 > RW_INDEX_CAP && !rw_index_grow()) return 0;
  u32 mask = RW_INDEX_CAP - 1;
  u32 h    = (u32)rw_hash(key) & mask;
  while (RW_INDEX[h] != 0) {
    if (RW_STATES[RW_INDEX[h] - 1].key == key) return RW_INDEX[h];
    h = (h + 1) & mask;
  }
  if (RW_STATES_LEN == RW_STATES_CAP) {
    u32 cap = (RW_STATES_CAP != 0) ? RW_STATES_CAP * 2 : 256;
    RwState *grown = (RwState *)realloc(RW_STATES, (size_t)cap * sizeof(RwState));
    if (grown == NULL) return 0;
    RW_STATES     = grown;
    RW_STATES_CAP = cap;
  }
  RwState *st = &RW_STATES[RW_STATES_LEN];
  memset(st, 0, sizeof *st);
  st->key = key;
  if (!rw_set_new(&st->readers) || !rw_set_new(&st->firers)) return 0;
  RW_INDEX[h] = ++RW_STATES_LEN;
  return RW_STATES_LEN;
}

// The state an ASSIGN supersedes: its dst operand resolved through view
// movement ops (the chain materialize aliases to the target buffer).  An AFTER
// there is the state its write left.
static int rw_sup_key(Term dst, u64 *key) {
  Term t = rw_resolve(dst);
  for (int hops = 0; hops < 256; hops++) {
    if (term_tag(t) != TAG_UOP || !op_is_view_movement((u8)term_ext(t))) break;
    t = rw_resolve(heap_read(term_val(t) + 0));
  }
  if (term_tag(t) == TAG_UOP && term_ext(t) == UOP_AFTER) {
    t = rw_resolve(heap_read(term_val(t) + 1));
  }
  if (term_tag(t) == TAG_UOP && term_ext(t) == UOP_ASSIGN) {
    *key = term_val(t);
    return 1;
  }
  if (term_tag(t) == TAG_UOP && term_ext(t) == UOP_KERNEL) t = heap_read(term_val(t) + 0);
  if (term_tag(t) != TAG_TEN) return 0;
  u32 tid = (u32)term_val(t);
  if (tid == 0 || tid >= TENS_NEXT) return 0;
  *key = rw_base_key(tid);
  return 1;
}

// A kernel reads its inputs when it fires, and a pending output fires its
// producer first (kernel_fire_by_id), so its reads belong to the root.
static int rw_push_kernel(u32 kid) {
  int first = rw_first_kernel(kid);
  if (first <= 0) {
    return first == 0;
  }
  KernelEntry const *ke = &KERNELS[kid];
  for (u32 i = 0; i < ke->n_inputs; i++) {
    u32 tid = (ke->input_tids != NULL) ? ke->input_tids[i] : 0;
    if (tid != 0) {
      if (!rw_push(term_new(0, TAG_TEN, 0, tid), RW_EDGE_READ)) return 0;
    } else if (ke->input_terms != NULL && ke->input_terms[i] != 0) {
      if (!rw_push(ke->input_terms[i], RW_EDGE_READ)) return 0;
    }
  }
  return 1;
}

static int rw_read_ten(u32 tid, u32 r) {
  if (tid == 0 || tid >= TENS_NEXT) return 1;
  u32 s = rw_state(rw_base_key(tid));
  if (s == 0) return 0;
  rw_set_add(RW_STATES[s - 1].readers, r);
  return rw_push_kernel(TENS[tid].producer_kid);
}

static int rw_note_assign(u64 loc, u32 edge, u32 r) {
  u32 s = rw_state(loc);
  if (s == 0) return 0;
  if (!RW_STATES[s - 1].sup_done) {
    RW_STATES[s - 1].sup_done = 1;
    u64 key;
    if (rw_sup_key(heap_read(loc + 0), &key)) {
      u32 sup = rw_state(key);
      if (sup == 0) return 0;
      RW_STATES[s - 1].sup = sup;
    }
  }
  rw_set_add(RW_STATES[s - 1].firers, r);
  if (edge == RW_EDGE_READ) rw_set_add(RW_STATES[s - 1].readers, r);
  return 1;
}

// Push the heap children of node `t`.  Only a view movement op reached as
// an ASSIGN dst passes the dst role to its source.  An AFTER reads the state
// its write leaves, so its buffer is no read of the prior state.
static int rw_push_children(Term t, u32 edge) {
  u64 loc = term_val(t);
  switch (term_tag(t)) {
    case TAG_UOP: {
      u8 op = (u8)term_ext(t);
      if (op == UOP_ASSIGN) {
        return rw_push(heap_read(loc + 1), RW_EDGE_READ)
            && rw_push(heap_read(loc + 0), RW_EDGE_DST);
      }
      if (op == UOP_AFTER) {
        return rw_push(heap_read(loc + 1), edge == RW_EDGE_DST ? RW_EDGE_DST : RW_EDGE_READ)
            && rw_push(heap_read(loc + 0), RW_EDGE_DST);
      }
      u32 child = (edge == RW_EDGE_DST && op_is_view_movement(op)) ? RW_EDGE_DST : RW_EDGE_READ;
      u8  ar    = uop_arity(op);
      for (u8 i = 0; i < ar; i++) {
        if (!rw_push(heap_read(loc + i), child)) return 0;
      }
      return 1;
    }
    case TAG_DP0:
    case TAG_DP1: {
      // A grad cell is [y, gy, target]; its chain rule reads y and gy.
      if (!rw_push(heap_read(loc), RW_EDGE_READ)) return 0;
      if (term_ext(t) & DUP_GRAD_FLAG) return rw_push(heap_read(loc + 1), RW_EDGE_READ);
      return 1;
    }
    case TAG_LAM:
    case TAG_DUP:
      return rw_push(heap_read(loc), RW_EDGE_READ);
    case TAG_APP:
    case TAG_SUP:
    case TAG_OP2:
    case TAG_MAT:
      return rw_push(heap_read(loc), RW_EDGE_READ)
          && rw_push(heap_read(loc + 1), RW_EDGE_READ);
    case TAG_CTR: {
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        if (!rw_push(heap_read(loc + 1 + i), RW_EDGE_READ)) return 0;
      }
      return 1;
    }
    default:
      return 1;
  }
}

// 1 when some root reaches a UOP_ASSIGN, 0 when none does, -1 on OOM.
// One epoch covers every root: this only asks whether an ASSIGN exists.
static int rw_any_assign(Term const *roots, u32 n) {
  rw_epoch_next();
  for (u32 i = 0; i < n; i++) {
    RW_STACK_LEN = 0;
    if (!rw_push(roots[i], RW_EDGE_ROOT)) return -1;
    while (RW_STACK_LEN > 0) {
      Term t   = rw_resolve(RW_STACK[--RW_STACK_LEN].t);
      u8   tag = term_tag(t);
      if (!rw_is_node(tag)) continue;
      if (tag == TAG_UOP && term_ext(t) == UOP_KERNEL) continue;
      int first = rw_first_visit(term_val(t), RW_EDGE_READ);
      if (first < 0) {
        return -1;
      }
      if (first == 0) {
        continue;
      }
      if (tag == TAG_UOP && term_ext(t) == UOP_ASSIGN) return 1;
      if (!rw_push_children(t, RW_EDGE_READ)) return -1;
    }
  }
  return 0;
}

static RwRootLoc *rw_rootloc_slot(u64 loc) {
  u32 h = (u32)rw_hash(loc) & (RW_ROOTLOC_CAP - 1);
  while (RW_ROOTLOC[h].used && RW_ROOTLOC[h].loc != loc) {
    h = (h + 1) & (RW_ROOTLOC_CAP - 1);
  }
  return &RW_ROOTLOC[h];
}

// Size the per-call tables for n roots; 0 on OOM.
static int rw_tables_for(u32 n) {
  RW_W        = (n + 63) / 64;
  RW_POOL_LEN = 0;
  if (n > RW_ROOTS_CAP) {
    RwSet *succ = (RwSet *)realloc(RW_WAR_SUCC, (size_t)n * sizeof(RwSet));
    if (succ == NULL) return 0;
    RW_WAR_SUCC = succ;
    RwSet *pred = (RwSet *)realloc(RW_RAW_PRED, (size_t)n * sizeof(RwSet));
    if (pred == NULL) return 0;
    RW_RAW_PRED  = pred;
    RW_ROOTS_CAP = n;
  }
  u32 cap = 512;
  while (cap < 2 * n) cap *= 2;
  if (cap > RW_ROOTLOC_CAP) {
    RwRootLoc *rl = (RwRootLoc *)realloc(RW_ROOTLOC, (size_t)cap * sizeof(RwRootLoc));
    if (rl == NULL) return 0;
    RW_ROOTLOC     = rl;
    RW_ROOTLOC_CAP = cap;
  }
  memset(RW_ROOTLOC, 0, (size_t)RW_ROOTLOC_CAP * sizeof(RwRootLoc));
  for (u32 i = 0; i < n; i++) {
    if (!rw_set_new(&RW_WAR_SUCC[i]) || !rw_set_new(&RW_RAW_PRED[i])) return 0;
  }
  return 1;
}

// Record the reads and ASSIGNs reached by root `r`.  0 on OOM.
static int rw_walk_root(Term root, u32 r) {
  rw_epoch_next();
  RW_STACK_LEN = 0;
  if (!rw_push(root, RW_EDGE_ROOT)) return 0;
  while (RW_STACK_LEN > 0) {
    RwItem it   = RW_STACK[--RW_STACK_LEN];
    Term   t    = rw_resolve(it.t);
    u32    edge = it.edge;
    u8     tag  = term_tag(t);
    if (tag == TAG_TEN) {
      if (edge == RW_EDGE_READ && !rw_read_ten((u32)term_val(t), r)) return 0;
      continue;
    }
    if (!rw_is_node(tag)) continue;
    u64 loc = term_val(t);
    if (tag == TAG_UOP && term_ext(t) == UOP_KERNEL) {
      Term out = heap_read(loc + 0);
      if (edge == RW_EDGE_READ && term_tag(out) == TAG_TEN) {
        if (!rw_read_ten((u32)term_val(out), r)) return 0;
      }
      if (!rw_push_kernel((u32)term_val(heap_read(loc + 1)))) return 0;
      continue;
    }
    int first = rw_first_visit(loc, edge);
    if (first < 0) {
      return 0;
    }
    if (first == 0) {
      continue;
    }
    if (edge != RW_EDGE_ROOT) {
      RwRootLoc *rl = rw_rootloc_slot(loc);
      if (rl->used) {
        rw_set_or(RW_RAW_PRED[r], rl->roots);
        if (rl->opaque) continue;
      }
      if (tag == TAG_UOP && term_ext(t) == UOP_ASSIGN && !(rl->used && rl->copy)) {
        RW_WALK_WROTE = 1;
      }
    }
    if (tag == TAG_UOP && term_ext(t) == UOP_ASSIGN && !rw_note_assign(loc, edge, r)) return 0;
    if (!rw_push_children(t, edge)) return 0;
  }
  return 1;
}

// Order roots[0..n) for realize_many; roots[n_plain..n) are
// realize_waves_hoist's copies.  Returns the number of waves (>= 1)
// and fills order[] with root indices in execution order and wave_end[w]
// with the end of wave w in order[]; returns 0 when the roots' WAR edges
// form a cycle.  A bundle with no ASSIGN, or one the analysis cannot
// finish (OOM), is a single wave in the given order; *has_assign reports
// whether some root reaches an ASSIGN.
fn u32 realize_waves(Term const *roots, u32 n, u32 n_plain, u32 *order, u32 *wave_end,
                     u8 *has_assign) {
  *has_assign = 0;
  for (u32 i = 0; i < n; i++) order[i] = i;
  wave_end[0] = n;
  if (n < 2) return 1;
  if (rw_any_assign(roots, n) != 1) return 1;
  *has_assign = 1;

  RW_STATES_LEN = 0;
  if (RW_INDEX != NULL) memset(RW_INDEX, 0, RW_INDEX_CAP * sizeof(u32));
  if (!rw_tables_for(n)) return 1;
  for (u32 i = 0; i < n; i++) {
    Term t = rw_resolve(roots[i]);
    if (!rw_is_node(term_tag(t))) continue;
    RwRootLoc *rl = rw_rootloc_slot(term_val(t));
    if (!rl->used) {
      if (!rw_set_new(&rl->roots)) return 1;
      rl->used = 1;
      rl->loc  = term_val(t);
    }
    if (i >= n_plain) rl->copy = 1;
    rw_set_add(rl->roots, i);
  }
  // The copies first: each that reaches no write but copies is opaque to the
  // roots walked after it.
  for (u32 r = n_plain; r < n; r++) {
    RW_WALK_WROTE = 0;
    if (!rw_walk_root(roots[r], r)) return 1;
    Term t = rw_resolve(roots[r]);
    if (!RW_WALK_WROTE && rw_is_node(term_tag(t))) rw_rootloc_slot(term_val(t))->opaque = 1;
  }
  for (u32 r = 0; r < n_plain; r++) {
    if (!rw_walk_root(roots[r], r)) return 1;
  }

  for (u32 s = 0; s < RW_STATES_LEN; s++) {
    RwState const *a = &RW_STATES[s];
    if (a->sup == 0) continue;
    RwSet rd = RW_STATES[a->sup - 1].readers;
    for (u32 w = 0; w < RW_W; w++) {
      u64 src = RW_POOL[rd + w] & ~RW_POOL[a->firers + w];
      while (src != 0) {
        u32 j = (w << 6) + (u32)__builtin_ctzll(src);
        src &= src - 1;
        rw_set_or(RW_WAR_SUCC[j], a->firers);
      }
    }
  }

  // Kahn over the WAR edges, CTR-ordered queue; a WAR edge j -> i puts i
  // at least one wave after j.
  u32 *indeg = (u32 *)calloc(3 * (size_t)n, sizeof(u32));
  if (indeg == NULL) return 1;
  u32 *level = indeg + n;
  u32 *queue = indeg + 2 * (size_t)n;
  for (u32 j = 0; j < n; j++) {
    for (u32 i = 0; i < n; i++) {
      if (rw_set_has(RW_WAR_SUCC[j], i)) indeg[i]++;
    }
  }
  u32 head = 0, tail = 0;
  for (u32 i = 0; i < n; i++) {
    if (indeg[i] == 0) queue[tail++] = i;
  }
  u32 n_waves = 1;
  while (head < tail) {
    u32 j = queue[head++];
    for (u32 i = 0; i < n; i++) {
      if (!rw_set_has(RW_WAR_SUCC[j], i)) continue;
      if (level[i] < level[j] + 1) level[i] = level[j] + 1;
      if (level[i] + 1 > n_waves) n_waves = level[i] + 1;
      if (--indeg[i] == 0) queue[tail++] = i;
    }
  }
  if (tail < n || n_waves == 1) {
    free(indeg);
    return tail < n ? 0 : 1;
  }

  // Inside a wave, a root runs after the roots whose term it reaches;
  // ties keep CTR order.
  RwSet pending;
  if (!rw_set_new(&pending)) {
    free(indeg);
    return 1;
  }
  u32 pos = 0;
  for (u32 w = 0; w < n_waves; w++) {
    for (u32 i = 0; i < n; i++) {
      if (level[i] == w) rw_set_add(pending, i);
    }
    for (;;) {
      u32 pick = n, first = n;
      for (u32 i = 0; i < n && pick == n; i++) {
        if (!rw_set_has(pending, i)) continue;
        if (first == n) first = i;
        u64 waiting = 0;
        for (u32 x = 0; x < RW_W; x++) {
          u64 preds = RW_POOL[RW_RAW_PRED[i] + x];
          if (x == (i >> 6)) preds &= ~(1ULL << (i & 63));
          waiting |= preds & RW_POOL[pending + x];
        }
        if (waiting == 0) pick = i;
      }
      if (first == n) break;
      if (pick == n) pick = first;
      rw_set_del(pending, pick);
      order[pos++] = pick;
    }
    wave_end[w] = pos;
  }
  free(indeg);
  return n_waves;
}

// ---- realize_waves_hoist: a prior-state read out of its overwrite's root ----
//
// Root edges cannot order a read of a buffer state against a write that
// supersedes it under the SAME root: wnf fires the write when the root reaches
// it, and a kernel of the root that reads the old state may run after it
// (`a.assign(x); a + a_old * 3`, a read between two writes).  tinygrad orders
// those per kernel and raises "cycle detected" where one kernel would need both
// states (test_assign.py:183-196 and 820-843, each marked TODO there, where
// the intended value is the read realized before the write).  So each such
// read, the largest subterm that reads the state and holds no write
// superseding it, is copied in an earlier root: ASSIGN(a new buffer, subterm)
// joins the bundle and the roots read the copy, which realize_waves orders
// before the write.  A read inside the superseding write's own src needs no
// copy, as the write's src fires before its store.
//
// Root granularity also makes cycles that kernels would not: two roots each
// reading the state the other overwrites, as two param updates over one
// backward do (tinygrad realizes the reads in kernels of their own first).
// On such a cycle the cross pass copies the reads in every root that does
// not overwrite the state it reads, each read holding no write, so the roots
// that read a copy no longer read the states it does.

// One state's reads are copied per round; a backstop on the rounds.
enum { RH_ROUNDS = 1024 };

typedef struct { Term w; u64 key; } RhWrite;

// Per UOp node, over the bundle's superseded states: the states it holds a
// write superseding (sup) and the states it reads outside such a write (read),
// and whether it holds any write (copies aside).
typedef struct {
  UOpMap row;    // node -> 1 + its row
  u64   *bits;   // per row: `words` sup words, then `words` read words
  u8    *anyw;   // per row
  u32    rows, cap, wcap, words;
} RhBits;

// A from -> to list for uop_substitute_many.
typedef struct { Term *from, *to; u32 n, cap; } RhMap;

static void *rh_grow(void *p, u32 *cap, u32 need, size_t elem) {
  if (need <= *cap) return p;
  u32 c = *cap ? *cap : 64;
  while (c < need) c *= 2;
  void *q = realloc(p, (size_t)c * elem);
  if (q == NULL) thvm_fatal("realize_waves_hoist: out of memory");
  *cap = c;
  return q;
}

static void rh_map_add(RhMap *m, Term from, Term to) {
  if (m->n == m->cap) {
    u32   cap = m->cap ? 2 * m->cap : 16;
    Term *f   = (Term *)realloc(m->from, (size_t)cap * sizeof(Term));
    Term *t   = (Term *)realloc(m->to, (size_t)cap * sizeof(Term));
    if (f == NULL || t == NULL) thvm_fatal("realize_waves_hoist: out of memory");
    m->from = f;
    m->to   = t;
    m->cap  = cap;
  }
  m->from[m->n] = from;
  m->to[m->n++] = to;
}

// The state write w supersedes: an ASSIGN's dst or an AFTER's base, through
// view movement ops (a KV-cache row), as rw_sup_key; 0 when it is neither a
// buffer nor a pending write.
static u64 rh_prior_key(Term w) {
  Term p = term_resolve(heap_read(term_val(w) + 0));
  for (int hops = 0; hops < 256; hops++) {
    if (term_tag(p) != TAG_UOP || !op_is_view_movement((u8)term_ext(p))) break;
    p = term_resolve(heap_read(term_val(p) + 0));
  }
  if (term_tag(p) == TAG_UOP && (term_ext(p) == UOP_ASSIGN || term_ext(p) == UOP_AFTER)) {
    return term_val(p);
  }
  if (term_tag(p) == TAG_UOP && term_ext(p) == UOP_KERNEL) p = heap_read(term_val(p) + 0);
  if (term_tag(p) != TAG_TEN) return 0;
  u32 tid = (u32)term_val(p);
  if (tid == 0 || tid >= TENS_NEXT) return 0;
  return rw_base_key(tid);
}

// A copy this pass made: an ASSIGN into one of its new buffers.
static int rh_is_copy(Term t, UOpMap const *copies) {
  Term v;
  return term_tag(t) == TAG_UOP && term_ext(t) == UOP_ASSIGN
      && uop_map_get(copies, heap_read(term_val(t) + 0), &v);
}

// The state t supersedes when t is a write (not a copy), else 0.
static u64 rh_write_key(Term t, UOpMap const *copies) {
  if (term_tag(t) != TAG_UOP || (term_ext(t) != UOP_ASSIGN && term_ext(t) != UOP_AFTER)) return 0;
  if (rh_is_copy(t, copies)) return 0;
  return rh_prior_key(t);
}

// Every write under the roots (not inside a KERNEL) with the state it supersedes.
static u32 rh_writes(Term const *roots, u32 n, UOpMap const *copies, RhWrite **out) {
  UOpWalk  w  = {0};
  RhWrite *ws = NULL;
  u32      nw = 0, cap = 0;
  for (u32 i = 0; i < n; i++) uop_walk_push(&w, roots[i]);
  Term t;
  while ((t = uop_walk_pop(&w)) != 0) {
    u64 key = rh_write_key(t, copies);
    if (key != 0) {
      ws       = (RhWrite *)rh_grow(ws, &cap, nw + 1, sizeof(RhWrite));
      ws[nw++] = (RhWrite){ t, key };
    }
    for (u32 s = 0; s < uop_src_count(t); s++) uop_walk_push(&w, uop_src_at(t, s));
  }
  uop_walk_free(&w);
  *out = ws;
  return nw;
}

// The superseded state a leaf (a buffer) is, as an index into kidx, or -1.
static int rh_leaf_key(Term c, UOpMap const *kidx) {
  Term r = term_resolve(c);
  if (term_tag(r) != TAG_TEN) return -1;
  u32 tid = (u32)term_val(r);
  if (tid == 0 || tid >= TENS_NEXT) return -1;
  Term v;
  return uop_map_get(kidx, (Term)rw_base_key(tid), &v) ? (int)v - 1 : -1;
}

static u64 *rh_sup(RhBits const *b, u32 r)  { return b->bits + (size_t)r * 2 * b->words; }
static u64 *rh_read(RhBits const *b, u32 r) { return rh_sup(b, r) + b->words; }
static int  rh_has(u64 const *words, u32 k) { return (int)((words[k >> 6] >> (k & 63)) & 1); }

static int rh_row_of(RhBits const *b, Term t, u32 *r) {
  Term v;
  if (term_tag(t) != TAG_UOP || !uop_map_get(&b->row, t, &v)) return 0;
  *r = (u32)v - 1;
  return 1;
}

// Post-order over the roots: a node's states are its sources', except that a
// write drops the reads of the state it supersedes (its src reads it before
// its store) and a write that is itself a superseded state reads as it.
static void rh_bits_fill(RhBits *b, Term const *roots, u32 n, UOpMap const *kidx,
                         UOpMap const *copies) {
  Term *stack = NULL;
  u32   sp = 0, scap = 0, r;
  for (u32 i = 0; i < n; i++) {
    if (term_tag(roots[i]) != TAG_UOP) continue;
    stack       = (Term *)rh_grow(stack, &scap, sp + 1, sizeof(Term));
    stack[sp++] = roots[i];
  }
  while (sp > 0) {
    Term t = stack[sp - 1];
    if (rh_row_of(b, t, &r)) {
      sp--;
      continue;
    }
    u32 ns      = uop_src_count(t);
    int pending = 0;
    for (u32 i = 0; i < ns; i++) {
      Term c = uop_src_at(t, i);
      if (c != 0 && term_tag(c) == TAG_UOP && !rh_row_of(b, c, &r)) {
        stack       = (Term *)rh_grow(stack, &scap, sp + 1, sizeof(Term));
        stack[sp++] = c;
        pending     = 1;
      }
    }
    if (pending) continue;
    sp--;
    b->bits  = (u64 *)rh_grow(b->bits, &b->cap, (b->rows + 1) * 2 * b->words, sizeof(u64));
    b->anyw  = (u8 *)rh_grow(b->anyw, &b->wcap, b->rows + 1, sizeof(u8));
    u32  row = b->rows++;
    u64 *sup = rh_sup(b, row), *rd = rh_read(b, row);
    memset(sup, 0, 2 * (size_t)b->words * sizeof(u64));
    b->anyw[row] = (term_ext(t) == UOP_ASSIGN || term_ext(t) == UOP_AFTER) && !rh_is_copy(t, copies);
    for (u32 i = 0; i < ns; i++) {
      Term c = uop_src_at(t, i);
      if (c == 0) continue;
      if (rh_row_of(b, c, &r)) {
        u64 const *cs = rh_sup(b, r), *cr = rh_read(b, r);
        for (u32 x = 0; x < b->words; x++) {
          sup[x] |= cs[x];
          rd[x]  |= cr[x];
        }
        b->anyw[row] |= b->anyw[r];
      } else {
        int k = rh_leaf_key(c, kidx);
        if (k >= 0) rd[k >> 6] |= 1ULL << (k & 63);
      }
    }
    Term v;
    u64  own = rh_write_key(t, copies);
    if (own != 0 && uop_map_get(kidx, (Term)own, &v)) {
      u32 k = (u32)v - 1;
      sup[k >> 6] |= 1ULL << (k & 63);
      rd[k >> 6]  &= ~(1ULL << (k & 63));
    }
    if ((term_ext(t) == UOP_ASSIGN || term_ext(t) == UOP_AFTER)
        && uop_map_get(kidx, (Term)term_val(t), &v)) {
      u32 k = (u32)v - 1;
      rd[k >> 6] |= 1ULL << (k & 63);
    }
    (void)uop_map_put(&b->row, t, (Term)(row + 1));
  }
  free(stack);
}

// The largest subterms that read state k (key) and hold no write superseding
// it, under the roots that hold such a write without being one; or with cross,
// the largest that read it and hold no write at all, under the roots that read
// it and hold no write superseding it.  A copy is no such subterm, and a copy
// that holds no write is no such root (its reads run in the first wave).  A
// node's read bits hold its sources' outside the write superseding a state, so
// a node without k's holds no such subterm: the walk skips it, and a chain of n
// writes takes n short walks, not n walks over the chain.
static u32 rh_frontier(RhBits const *b, Term const *roots, u32 n, u64 key, u32 k, int cross,
                       UOpMap const *kidx, UOpMap const *copies, Term **out) {
  UOpWalk w     = {0};
  UOpMap  seen  = {0};
  Term   *front = NULL;
  u32     nf    = 0, cap = 0, r;
  for (u32 i = 0; i < n; i++) {
    if (!rh_row_of(b, roots[i], &r) || (rh_is_copy(roots[i], copies) && !b->anyw[r])) continue;
    int sup = rh_has(rh_sup(b, r), k);
    if (rh_has(rh_read(b, r), k) && (cross ? !sup : sup && rh_write_key(roots[i], copies) != key)) {
      uop_walk_push(&w, roots[i]);
    }
  }
  Term t;
  while ((t = uop_walk_pop(&w)) != 0) {
    for (u32 i = 0; i < uop_src_count(t); i++) {
      Term c = uop_src_at(t, i);
      if (c == 0 || rh_write_key(c, copies) == key || rh_is_copy(c, copies)) continue;
      int reads;
      if (rh_row_of(b, c, &r)) {
        reads = rh_has(rh_read(b, r), k);
        if (reads && (rh_has(rh_sup(b, r), k) || (cross && b->anyw[r]))) {
          uop_walk_push(&w, c);
          continue;
        }
      } else {
        reads = rh_leaf_key(c, kidx) == (int)k;
      }
      if (reads && uop_map_put(&seen, c, 1)) {
        front       = (Term *)rh_grow(front, &cap, nf + 1, sizeof(Term));
        front[nf++] = c;
      }
    }
  }
  uop_walk_free(&w);
  uop_map_free(&seen);
  *out = front;
  return nf;
}

// Copy each read in front[0..nf) into a new buffer, add the copies to all[],
// and substitute them into all[0..*nall) with the writes superseding the state
// (ws entries with this key) kept whole, so a write's dst stays its buffer.
// The count of copies made.
static u32 rh_copy(Term **all, u32 *nall, u32 *acap, RhWrite const *ws, u32 nw, u64 key,
                   Term const *front, u32 nf, UOpMap *copies) {
  RhMap m    = {0};
  u32   made = 0, n0 = *nall;
  for (u32 i = 0; i < nw; i++) {
    if (ws[i].key == key) rh_map_add(&m, ws[i].w, ws[i].w);
  }
  for (u32 i = 0; i < nf; i++) {
    Shape sh;
    u32   dt;
    Term  h = term_resolve(front[i]);
    if (!term_shape_in(h, 0, &sh) || !term_dtype_in(h, 0, &dt) || shape_numel(sh) == 0) continue;
    Term dst  = term_new(0, TAG_TEN, dt, tensor_alloc(CURRENT_BACKEND, sh, dt));
    Term copy = uop_binary(UOP_ASSIGN, dst, front[i]);
    (void)uop_map_put(copies, dst, 1);
    rh_map_add(&m, front[i], copy);
    *all            = (Term *)rh_grow(*all, acap, *nall + 1, sizeof(Term));
    (*all)[(*nall)++] = copy;
    made++;
  }
  if (made != 0) uop_substitute_many(*all, n0, m.from, m.to, m.n);
  free(m.from);
  free(m.to);
  return made;
}

// Copy the prior-state reads that share a root with a write superseding their
// state into earlier roots, or with cross, the reads in the roots that hold no
// such write (see above).  roots[0..n) are the bundle's roots and
// roots[n..n+nc) the copies an earlier call made; all are rewritten to read
// the new copies, which come back in *extra (the caller frees it); the count
// of copies is returned.  With extra NULL it only answers whether some read
// needs a copy (1 or 0), allocating and rewriting nothing.  A copy's buffer is
// allocated here, so a realize hoists inside its pool scope.
fn u32 realize_waves_hoist(Term *roots, u32 n, u32 nc, int cross, Term **extra) {
  UOpMap copies = {0};
  u32    n0   = n + nc;
  u32    nall = n0, acap = 0, found = 0;
  Term  *all  = (Term *)rh_grow(NULL, &acap, n0, sizeof(Term));
  for (u32 i = 0; i < n0; i++) all[i] = term_resolve(roots[i]);
  for (u32 i = n; i < n0; i++) (void)uop_map_put(&copies, heap_read(term_val(all[i]) + 0), 1);
  for (u32 round = 0; round < RH_ROUNDS; round++) {
    RhWrite *ws = NULL;
    u32      nw = rh_writes(all, nall, &copies, &ws);
    if (nw == 0 || (nall == 1 && nw == 1 && ws[0].w == all[0])) {
      free(ws);
      break;
    }
    UOpMap kidx  = {0};
    u64   *keys  = NULL;
    u32    nkeys = 0, kcap = 0;
    for (u32 i = 0; i < nw; i++) {
      Term v;
      if (!uop_map_get(&kidx, (Term)ws[i].key, &v)) {
        (void)uop_map_put(&kidx, (Term)ws[i].key, (Term)(nkeys + 1));
        keys          = (u64 *)rh_grow(keys, &kcap, nkeys + 1, sizeof(u64));
        keys[nkeys++] = ws[i].key;
      }
    }
    RhBits b = { .words = (nkeys + 63) / 64 };
    rh_bits_fill(&b, all, nall, &kidx, &copies);
    int hoisted = 0;
    for (u32 k = 0; k < nkeys && !hoisted && !found; k++) {
      Term *front = NULL;
      u32   nf    = rh_frontier(&b, all, nall, keys[k], k, cross, &kidx, &copies, &front);
      if (nf != 0 && extra == NULL) {
        found = 1;
      } else if (nf != 0) {
        hoisted = rh_copy(&all, &nall, &acap, ws, nw, keys[k], front, nf, &copies) != 0;
      }
      free(front);
    }
    free(keys);
    free(b.bits);
    free(b.anyw);
    uop_map_free(&b.row);
    uop_map_free(&kidx);
    free(ws);
    if (found || !hoisted) break;
  }
  uop_map_free(&copies);
  u32 m = nall - n0;
  if (extra == NULL || m == 0) {
    free(all);
    if (extra != NULL) *extra = NULL;
    return extra == NULL ? found : 0;
  }
  for (u32 i = 0; i < n0; i++) roots[i] = all[i];
  memmove(all, all + n0, (size_t)m * sizeof(Term));
  *extra = all;
  return m;
}
