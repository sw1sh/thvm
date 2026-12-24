// codegen/profile.c - per-kernel introspection: FLOPS, dispatch
// route, source rendering hooks.  Backend-agnostic; the actual
// dispatch counters are bumped from the per-backend dispatchers
// (cpu_blas_dispatch, cpu_jit_dispatch, cpu_uop_walk).
//
// The ops and bytes of a kernel run are tinygrad's Estimates
// (renderer/__init__.py:16-61), taken over the lifted DAG, and every
// dispatch adds them to tinygrad's GlobalCounters.

// KDispatchKind is declared in thvm.h so the Metal .m file (compiled
// in a separate TU) can pass route ids back to cg_profile_record.

// Per-kid running counters.  Array indexed by kid; reset on
// thvm_init via cg_profile_reset.  Out-of-range kids ignored.
#define KPROFILE_CAP   65536
typedef struct {
  KDispatchKind kind;          // last route taken for this kid
  u32           timed;         // 1 once min_us holds a time
  u64           dispatch_count; // total fires
  u64           total_us;       // cumulative wall time
  // True GPU execution time, summed across fires.  Only populated on
  // the Metal backend when THVM_METAL_PROFILE_PEROP=1 (each kernel
  // then dispatches in its own command buffer, so
  // [cmd GPUEndTime]-[cmd GPUStartTime] is a per-kernel number).
  // Otherwise zero -- distinguish "no GPU samples" from "0 us".
  u64           gpu_us;
  u64           gpu_samples;    // # of GPU-time samples folded in
  // With THVM_KERNEL_PROFILE: the fastest fire, the floor at it
  // (cg_kernel_floor_us), and the largest floor over (time + 1 us) of any
  // fire, above 1 only if a machine figure under the floor is wrong.
  u64           min_us;
  double        floor_us;
  double        worst;
} KProfileSlot;
static KProfileSlot K_PROFILE[KPROFILE_CAP];
#define CG_PROFILE_SNAP 9
_Static_assert(sizeof(KProfileSlot) <= CG_PROFILE_SNAP * sizeof(u64), "the snapshot holds a slot");

fn void cg_profile_reset(void) {
  memset(K_PROFILE, 0, sizeof(K_PROFILE));
}

// tinygrad's Estimates.from_uops (renderer/__init__.py:26-61) over a lifted
// DAG, where a node runs once per value of the RANGE axes it reads, its free
// axes (a REDUCE binds its own): an ALU node charges the product of their
// extents in ops, unless an address reads it (tinygrad estimates kernels
// with ignore_indexing, codegen/__init__.py:437, at the pinned commit), and
// a REDUCE one combine per iteration of its source, and a
// buffer's loads, and apart its stores, charge the bytes their addresses
// span, capped at the buffer's size (at the bounds of its symbolic dims, as
// tinygrad's max_numel).  Free axes are a bitmask over the first 64 axes met;
// a node past them charges as if it ran once.
//
// The walk keeps the charges as a closed form in the axes' extents, as
// tinygrad's Estimates are symbolic: ops is a sum of terms coef * the product
// of the term's axes' extents, and a buffer's bytes the sum of its terms,
// capped.  A kvar extent takes its bound value each time the form is
// evaluated, so a symbolic kernel counts the extents it runs.
//
// The same walk keeps what a kernel's floor (codegen/roofline.c) needs: each
// op's lane bytes, the narrowest element among its value and operands, as
// two more sums (every op but a conversion, and apart the floating-point
// arithmetic), and each access a run cannot skip, a load outside every
// IWHERE branch or a store, with its address read as sum(coef * RANGE) +
// offset, the form whose distinct elements tests/atp/kernel_cost/Roofline.wl
// counts.
#define CG_EST_OPS      UINT32_MAX
#define CG_EST_LANES    (UINT32_MAX - 1)
#define CG_EST_FP_LANES (UINT32_MAX - 2)
#define CG_EST_FL_OPS   (UINT32_MAX - 3)
#define CG_EST_ACC_AXES 16
typedef struct {
  u64 axes;
  u64 coef;
  u32 buf;   // CG_EST_OPS or a lane sum, or the buffer whose bytes the term charges
} CgEstTerm;

typedef struct {
  u32 buf;
  u8  store;
  u8  n;                        // affine axes, or CG_EST_ACC_AXES + 1 when the address is not affine
  u8  axis[CG_EST_ACC_AXES];    // slots in the form's axes
  i64 coef[CG_EST_ACC_AXES];
} CgEstAccess;

struct CgEstForm {
  u32          n_axes, n_bufs, n_terms, n_acc;
  u8           symbolic;
  u8           tc;            // a tensor-core template (UOP_OPT_TC)
  u8           narrow;        // the narrowest element any of its values has
  u64          ops, mem;      // the value, when no extent is a kvar
  u32          axis_ext[64];  // packed: KVAR_BASE | id marks a kvar
  u64          buf_bytes[64];
  u8           buf_isz[64];
  CgEstAccess *acc;           // after the terms, in the same block
  CgEstTerm    terms[];
};
typedef struct CgEstForm CgEstForm;

// A node met: its free axes, and the axes of the ops it charges unless it
// computes an address (tinygrad's ignore_indexing, codegen/__init__.py:437);
// its element's bytes and kind, its lane bytes and whether the floor counts
// it.
typedef struct {
  u64 loc;      // term_val + 1; 0 is an empty slot
  u64 axes;
  u64 charge;
  u8  charged;
  u8  address;
  u8  size;
  u8  flt;
  u8  width;
  u8  floor;    // 1 counted by the floor, 2 also as floating-point arithmetic
  u8  seen;     // met by the walk of the accesses a run cannot skip
} CgEstNode;

typedef struct {
  CgEstNode *memo;
  u32        memo_cap, memo_n;
  Term      *addrs;
  u32        n_addrs, addrs_cap;
  u32        axis_id[64];
  u32        axis_ext[64];
  u32        n_axes;
  Term         buf[64];
  u8           buf_store[64];
  u64          buf_bytes[64];
  u8           buf_isz[64];
  u32          n_bufs;
  CgEstTerm   *terms;
  u32          n_terms, terms_cap;
  CgEstAccess *acc;
  u32          n_acc, acc_cap;
  u8           tc;
  u8           narrow;
} CgEst;

static u64 cg_est_mul(u64 a, u64 b) {
  return b != 0 && a > UINT64_MAX / b ? UINT64_MAX : a * b;
}

static u64 cg_est_add(u64 a, u64 b) {
  return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

static void cg_est_term(CgEst *e, u64 axes, u64 coef, u32 buf) {
  for (u32 i = 0; i < e->n_terms; i++) {
    if (e->terms[i].axes == axes && e->terms[i].buf == buf) {
      e->terms[i].coef = cg_est_add(e->terms[i].coef, coef);
      return;
    }
  }
  if (e->n_terms == e->terms_cap) {
    u32 cap = e->terms_cap ? 2 * e->terms_cap : 16;
    CgEstTerm *t = (CgEstTerm *)realloc(e->terms, cap * sizeof *t);
    if (t == NULL) {
      return;
    }
    e->terms = t;
    e->terms_cap = cap;
  }
  e->terms[e->n_terms++] = (CgEstTerm){axes, coef, buf};
}

static u64 cg_est_axis(CgEst *e, u32 id, u32 ext) {
  for (u32 i = 0; i < e->n_axes; i++) {
    if (e->axis_id[i] == id) {
      return 1ull << i;
    }
  }
  if (e->n_axes == 64) {
    return 0;
  }
  e->axis_id[e->n_axes] = id;
  e->axis_ext[e->n_axes] = ext;
  return 1ull << e->n_axes++;
}

// The buffer's slot, or UINT32_MAX for one that is not global memory.
static u32 cg_est_slot(CgEst *e, Term buf, u8 store) {
  if (term_tag(buf) != TAG_UOP || term_ext(buf) != UOP_BUFFER || uop_buffer_scope(buf) != UOP_SCOPE_GLOBAL) {
    return UINT32_MAX;
  }
  u64 isz = dtype_itemsize(uop_buffer_dtype(buf));
  u32 k = 0;
  while (k < e->n_bufs && !(e->buf[k] == buf && e->buf_store[k] == store)) {
    k++;
  }
  if (k == e->n_bufs) {
    if (k == 64) {
      return UINT32_MAX;
    }
    u64 numel = 1;
    for (u32 d = 0; d < uop_buffer_ndim(buf); d++) {
      numel = cg_est_mul(numel, kvar_extent_static(uop_buffer_dim(buf, d)));
    }
    e->buf[k] = buf;
    e->buf_store[k] = store;
    e->buf_bytes[k] = cg_est_mul(numel, isz);
    e->buf_isz[k] = (u8)isz;
    e->n_bufs++;
  }
  return k;
}

static void cg_est_access(CgEst *e, Term buf, u64 axes, u8 store) {
  u32 k = cg_est_slot(e, buf, store);
  if (k != UINT32_MAX) {
    cg_est_term(e, axes, e->buf_isz[k], k);
  }
}

static CgEstNode *cg_est_find(CgEst *e, u64 loc) {
  u32 h = (u32)((loc * 0x9E3779B97F4A7C15ull) >> 40) & (e->memo_cap - 1);
  while (e->memo[h].loc != 0) {
    if (e->memo[h].loc == loc + 1) {
      return &e->memo[h];
    }
    h = (h + 1) & (e->memo_cap - 1);
  }
  return NULL;
}

static void cg_est_address(CgEst *e, Term a) {
  if (e->n_addrs == e->addrs_cap) {
    u32 cap = e->addrs_cap ? 2 * e->addrs_cap : 16;
    Term *t = (Term *)realloc(e->addrs, cap * sizeof *t);
    if (t == NULL) {
      return;
    }
    e->addrs = t;
    e->addrs_cap = cap;
  }
  e->addrs[e->n_addrs++] = a;
}

// The element bytes and kind of a node the walk has met; 1 byte for any other
// term, the narrowest, so a floor never counts fewer lanes than there are.
static u8 cg_est_size(CgEst *e, Term t, u8 *flt) {
  CgEstNode const *n = term_tag(t) == TAG_UOP ? cg_est_find(e, term_val(t)) : NULL;
  if (flt != NULL) {
    *flt = n != NULL ? n->flt : 0;
  }
  return n != NULL ? n->size : 1;
}

static u8 cg_est_dtype_size(u32 dt) {
  u32 s = dtype_itemsize(dt);
  return (u8)(s == 0 ? 1 : (s > 8 ? 8 : s));
}

// A node's element bytes and kind, and its lane bytes: the narrowest element
// among its value and the operands its instruction reads (an IWHERE's lanes
// are its branches').  Its children are met.
static void cg_est_elem(CgEst *e, Term t, CgEstNode *n) {
  u32 op  = term_ext(t);
  u64 loc = term_val(t);
  u8  f   = 0;
  n->size = 1;
  n->flt  = 0;
  switch (op) {
    case UOP_CONST: {
      Term num = heap_read(loc);
      if (term_tag(num) == TAG_NUM) {
        n->size = cg_est_dtype_size(term_ext(num));
        n->flt  = dtype_is_float(term_ext(num)) != 0;
      }
      n->width = n->size;
      return;
    }
    case UOP_CAST:
    case UOP_BITCAST: {
      Term num = heap_read(loc + 1);
      if (term_tag(num) == TAG_NUM) {
        n->size = cg_est_dtype_size((u32)term_val(num));
        n->flt  = dtype_is_float((u32)term_val(num)) != 0;
      }
      u8 s = cg_est_size(e, heap_read(loc), NULL);
      n->width = s < n->size ? s : n->size;
      return;
    }
    case UOP_INDEX_E: {
      Term b = heap_read(loc);
      if (term_tag(b) == TAG_UOP && term_ext(b) == UOP_BUFFER) {
        n->size = cg_est_dtype_size(uop_buffer_dtype(b));
        n->flt  = dtype_is_float(uop_buffer_dtype(b)) != 0;
      }
      n->width = n->size;
      return;
    }
    case UOP_RANGE:
    case UOP_DEFINE_VAR:
      n->size = n->width = 4;
      return;
    case UOP_IWHERE: {
      u8 a = cg_est_size(e, heap_read(loc + 1), &f);
      u8 b = cg_est_size(e, heap_read(loc + 2), NULL);
      n->size = n->width = a < b ? a : b;
      n->flt  = f;
      return;
    }
    case UOP_OPT:
      n->size = n->width = cg_est_size(e, uop_opt_target(t), &f);
      n->flt  = f;
      return;
    case UOP_REDUCE:
      n->size = n->width = cg_est_size(e, uop_reduce_src(t), &f);
      n->flt  = f;
      return;
    default: {
      u8 w = 8;
      for (u8 i = 0; i < uop_arity((u8)op) && i < MAX_UOP_SRC; i++) {
        u8 s = cg_est_size(e, heap_read(loc + i), i == 0 ? &f : NULL);
        w = s < w ? s : w;
      }
      n->size  = (op == UOP_CMPLT || op == UOP_CMPEQ || op == UOP_ILT) ? 1 : w;
      n->flt   = (op == UOP_CMPLT || op == UOP_CMPEQ || op == UOP_ILT) ? 0 : f;
      n->width = n->size < w ? n->size : w;
      return;
    }
  }
}

// Whether the floor counts a charged node, and as floating-point arithmetic,
// which only the floating-point pipes execute: a conversion may cost nothing
// and is not counted; a negation, select or bit operation may run on integer
// units and counts in the first sum alone.
static u8 cg_est_floor_kind(CgEst *e, Term t) {
  u32 op = term_ext(t);
  u8  f  = 0;
  switch (op) {
    case UOP_CAST:
    case UOP_BITCAST:
      return 0;
    case UOP_ADD: case UOP_MUL: case UOP_RECIP: case UOP_EXP2: case UOP_LOG2:
    case UOP_SQRT: case UOP_SIN: case UOP_POW:
      (void)cg_est_size(e, t, &f);
      return f ? 2 : 1;
    case UOP_CMPLT:
    case UOP_CMPEQ:
      (void)cg_est_size(e, heap_read(term_val(t)), &f);
      return f ? 2 : 1;
    case UOP_REDUCE:
      (void)cg_est_size(e, uop_reduce_src(t), &f);
      return f ? 2 : 1;
    default:
      return 1;
  }
}

static u64 cg_est_axes(CgEst *e, Term t, u32 depth) {
  if (term_tag(t) != TAG_UOP || depth > 4096) {
    return 0;
  }
  u64 loc = term_val(t);
  CgEstNode const *seen = cg_est_find(e, loc);
  if (seen != NULL) {
    return seen->axes;
  }
  u32 op = term_ext(t);
  u64 axes = 0, charge = 0;
  u8  charged = 0;
  switch (op) {
    case UOP_RANGE:
      axes = cg_est_axis(e, uop_range_axis_id(t), uop_range_extent(t));
      break;
    case UOP_OPT:
      axes = cg_est_axes(e, uop_opt_target(t), depth + 1);
      e->tc |= uop_opt_kind(t) == UOP_OPT_TC;
      break;
    case UOP_REDUCE: {
      axes = cg_est_axes(e, uop_reduce_src(t), depth + 1);
      charge = axes;
      charged = 1;
      for (u32 i = 0; i < uop_reduce_n_axes(t); i++) {
        axes &= ~cg_est_axis(e, uop_reduce_axis(t, i), 1);
      }
      break;
    }
    case UOP_INDEX_E:
      axes = cg_est_axes(e, heap_read(loc + 1), depth + 1);
      cg_est_access(e, heap_read(loc + 0), axes, 0);
      cg_est_address(e, heap_read(loc + 1));
      break;
    case UOP_STORE:
      axes = cg_est_axes(e, heap_read(loc + 1), depth + 1);
      cg_est_access(e, heap_read(loc + 0), axes, 1);
      cg_est_address(e, heap_read(loc + 1));
      axes |= cg_est_axes(e, heap_read(loc + 2), depth + 1);
      break;
    case UOP_AFTER:
      axes = cg_est_axes(e, heap_read(loc + 0), depth + 1) | cg_est_axes(e, heap_read(loc + 1), depth + 1);
      break;
    default: {
      for (u8 i = 0; i < uop_arity((u8)op) && i < MAX_UOP_SRC; i++) {
        axes |= cg_est_axes(e, heap_read(loc + i), depth + 1);
      }
      if (uop_is_unary_elementwise((u8)op) || uop_is_binary_elementwise((u8)op)
          || op == UOP_IADD || op == UOP_ISUB || op == UOP_IMUL || op == UOP_ILT || op == UOP_IWHERE) {
        charge = axes;
        charged = 1;
      }
      break;
    }
  }
  if (2 * (e->memo_n + 1) > e->memo_cap) {
    // Grow, rehashing, so the walk stays linear in the DAG.
    u32 cap = e->memo_cap * 2;
    CgEstNode *nm = (CgEstNode *)calloc(cap, sizeof *nm);
    if (nm == NULL) {
      return axes;
    }
    for (u32 k = 0; k < e->memo_cap; k++) {
      if (e->memo[k].loc == 0) continue;
      u32 g = (u32)(((e->memo[k].loc - 1) * 0x9E3779B97F4A7C15ull) >> 40) & (cap - 1);
      while (nm[g].loc != 0) g = (g + 1) & (cap - 1);
      nm[g] = e->memo[k];
    }
    free(e->memo);
    e->memo = nm;
    e->memo_cap = cap;
  }
  CgEstNode node = {loc + 1, axes, charge, charged, 0, 1, 0, 1, 0, 0};
  cg_est_elem(e, t, &node);
  e->narrow = node.size < e->narrow ? node.size : e->narrow;
  u32 h = (u32)((loc * 0x9E3779B97F4A7C15ull) >> 40) & (e->memo_cap - 1);
  while (e->memo[h].loc != 0) h = (h + 1) & (e->memo_cap - 1);
  e->memo[h] = node;
  e->memo_n++;
  if (charged) {
    // After the insert: a REDUCE's or an op's kind reads its own element.
    CgEstNode *m = &e->memo[h];
    m->floor = cg_est_floor_kind(e, t);
  }
  return axes;
}

// Marks t and everything it reads, through the edges the walk took, as
// address computation.
static void cg_est_exclude(CgEst *e, Term t, u32 depth) {
  if (term_tag(t) != TAG_UOP || depth > 4096) {
    return;
  }
  u64 loc = term_val(t);
  CgEstNode *n = cg_est_find(e, loc);
  if (n == NULL || n->address) {
    return;
  }
  n->address = 1;
  u32 op = term_ext(t);
  switch (op) {
    case UOP_RANGE:
      break;
    case UOP_OPT:
      cg_est_exclude(e, uop_opt_target(t), depth + 1);
      break;
    case UOP_REDUCE:
      cg_est_exclude(e, uop_reduce_src(t), depth + 1);
      break;
    case UOP_INDEX_E:
      cg_est_exclude(e, heap_read(loc + 1), depth + 1);
      break;
    case UOP_STORE:
      cg_est_exclude(e, heap_read(loc + 1), depth + 1);
      cg_est_exclude(e, heap_read(loc + 2), depth + 1);
      break;
    case UOP_AFTER:
      cg_est_exclude(e, heap_read(loc + 0), depth + 1);
      cg_est_exclude(e, heap_read(loc + 1), depth + 1);
      break;
    default:
      for (u8 i = 0; i < uop_arity((u8)op) && i < MAX_UOP_SRC; i++) {
        cg_est_exclude(e, heap_read(loc + i), depth + 1);
      }
      break;
  }
}

// Adds k * t to an access's address form: RANGE, an integer CONST, OPT, IADD,
// ISUB and IMUL by a CONST; 0 for any other leaf.
static int cg_est_affine(CgEst *e, CgEstAccess *a, Term t, i64 k, u32 depth) {
  if (term_tag(t) != TAG_UOP || depth > 256 || k > ((i64)1 << 40) || k < -((i64)1 << 40)) {
    return 0;
  }
  u64 loc = term_val(t);
  switch (term_ext(t)) {
    case UOP_RANGE: {
      u64 bit = cg_est_axis(e, uop_range_axis_id(t), uop_range_extent(t));
      if (bit == 0) {
        return 0;
      }
      u8 slot = (u8)__builtin_ctzll(bit);
      for (u8 i = 0; i < a->n; i++) {
        if (a->axis[i] == slot) {
          a->coef[i] += k;
          return 1;
        }
      }
      if (a->n == CG_EST_ACC_AXES) {
        return 0;
      }
      a->axis[a->n] = slot;
      a->coef[a->n] = k;
      a->n++;
      return 1;
    }
    case UOP_CONST: {
      Term num = heap_read(loc);
      return term_tag(num) == TAG_NUM && !dtype_is_float(term_ext(num));
    }
    case UOP_OPT:
      return cg_est_affine(e, a, uop_opt_target(t), k, depth + 1);
    case UOP_IADD:
      return cg_est_affine(e, a, heap_read(loc), k, depth + 1) && cg_est_affine(e, a, heap_read(loc + 1), k, depth + 1);
    case UOP_ISUB:
      return cg_est_affine(e, a, heap_read(loc), k, depth + 1) && cg_est_affine(e, a, heap_read(loc + 1), -k, depth + 1);
    case UOP_IMUL:
      for (u32 i = 0; i < 2; i++) {
        Term c = heap_read(loc + i);
        if (term_tag(c) == TAG_UOP && term_ext(c) == UOP_CONST) {
          i64 v;
          if (!uop_const_int(c, &v)) {
            return 0;
          }
          return cg_est_affine(e, a, heap_read(loc + 1 - i), k * v, depth + 1);
        }
      }
      return 0;
    default:
      return 0;
  }
}

static void cg_est_record(CgEst *e, Term buf, Term addr, u8 store) {
  u32 k = cg_est_slot(e, buf, store);
  if (k == UINT32_MAX) {
    return;
  }
  if (e->n_acc == e->acc_cap) {
    u32 cap = e->acc_cap ? 2 * e->acc_cap : 8;
    CgEstAccess *a = (CgEstAccess *)realloc(e->acc, cap * sizeof *a);
    if (a == NULL) {
      return;
    }
    e->acc = a;
    e->acc_cap = cap;
  }
  CgEstAccess *a = &e->acc[e->n_acc++];
  memset(a, 0, sizeof *a);
  a->buf = k;
  a->store = store;
  if (!cg_est_affine(e, a, addr, 1, 0)) {
    a->n = CG_EST_ACC_AXES + 1;
  }
}

// Records the accesses every run makes: a store, and a load outside the
// branches of every IWHERE (its condition runs).
static void cg_est_reach(CgEst *e, Term t, u32 depth) {
  if (term_tag(t) != TAG_UOP || depth > 4096) {
    return;
  }
  u64 loc = term_val(t);
  CgEstNode *n = cg_est_find(e, loc);
  if (n == NULL || n->seen) {
    return;
  }
  n->seen = 1;
  u32 op = term_ext(t);
  switch (op) {
    case UOP_RANGE:
    case UOP_CONST:
      break;
    case UOP_OPT:
      cg_est_reach(e, uop_opt_target(t), depth + 1);
      break;
    case UOP_REDUCE:
      cg_est_reach(e, uop_reduce_src(t), depth + 1);
      break;
    case UOP_INDEX_E:
      cg_est_record(e, heap_read(loc), heap_read(loc + 1), 0);
      cg_est_reach(e, heap_read(loc + 1), depth + 1);
      break;
    case UOP_STORE:
      cg_est_record(e, heap_read(loc), heap_read(loc + 1), 1);
      cg_est_reach(e, heap_read(loc + 1), depth + 1);
      cg_est_reach(e, heap_read(loc + 2), depth + 1);
      break;
    case UOP_IWHERE:
      cg_est_reach(e, heap_read(loc), depth + 1);
      break;
    case UOP_AFTER:
      cg_est_reach(e, heap_read(loc + 0), depth + 1);
      cg_est_reach(e, heap_read(loc + 1), depth + 1);
      break;
    default:
      for (u8 i = 0; i < uop_arity((u8)op) && i < MAX_UOP_SRC; i++) {
        cg_est_reach(e, heap_read(loc + i), depth + 1);
      }
      break;
  }
}

// The distinct elements an access reads at least: its affine axes taken in
// order of growing |coef|, each kept while it exceeds the span of those kept
// before (Roofline.wl's mixedRadixInjective: the kept axes read distinct
// elements; a negative coefficient reflects its axis), and no fewer than its
// longest axis alone; one element for an address that is not affine.
static double cg_est_distinct(CgEstAccess const *a, u64 const *ext) {
  if (a->n > CG_EST_ACC_AXES) {
    return 1;
  }
  u64 mag[CG_EST_ACC_AXES], len[CG_EST_ACC_AXES];
  u32 m = 0;
  for (u32 i = 0; i < a->n; i++) {
    if (a->coef[i] != 0 && ext[a->axis[i]] > 1) {
      mag[m] = (u64)(a->coef[i] < 0 ? -a->coef[i] : a->coef[i]);
      len[m] = ext[a->axis[i]];
      m++;
    }
  }
  for (u32 i = 1; i < m; i++) {
    for (u32 j = i; j > 0 && mag[j - 1] > mag[j]; j--) {
      u64 tm = mag[j]; mag[j] = mag[j - 1]; mag[j - 1] = tm;
      u64 tl = len[j]; len[j] = len[j - 1]; len[j - 1] = tl;
    }
  }
  double kept = 1, span = 0, longest = 1;
  for (u32 i = 0; i < m; i++) {
    longest = (double)len[i] > longest ? (double)len[i] : longest;
    if ((double)mag[i] > span) {
      kept *= (double)len[i];
      span += (double)mag[i] * (double)(len[i] - 1);
    }
  }
  return kept > longest ? kept : longest;
}

// The floor's inputs at the current kvar binding (codegen/roofline.c).
static void cg_est_floor_eval(CgEstForm const *f, CgFloorInputs *in) {
  u64 ext[64];
  memset(in, 0, sizeof *in);
  in->tc = f->tc;
  for (u32 i = 0; i < f->n_axes; i++) {
    ext[i] = kvar_extent_runtime(f->axis_ext[i]);
    if (ext[i] == 0) {
      // A loop that runs no times: the run may do nothing.
      in->empty = 1;
      return;
    }
  }
  for (u32 t = 0; t < f->n_terms; t++) {
    u32 kind = f->terms[t].buf;
    if (kind != CG_EST_LANES && kind != CG_EST_FP_LANES && kind != CG_EST_FL_OPS) {
      continue;
    }
    double v = (double)f->terms[t].coef;
    for (u32 i = 0; i < f->n_axes; i++) {
      if ((f->terms[t].axes >> i) & 1) {
        v *= (double)ext[i];
      }
    }
    if (kind == CG_EST_LANES) {
      in->lanes += v;
    } else if (kind == CG_EST_FP_LANES) {
      in->fp_lanes += v;
    } else {
      in->tc_lanes += v * (double)f->narrow;
    }
  }
  double most[64] = {0};
  for (u32 k = 0; k < f->n_acc; k++) {
    CgEstAccess const *a = &f->acc[k];
    double d = cg_est_distinct(a, ext) * (double)f->buf_isz[a->buf];
    most[a->buf] = d > most[a->buf] ? d : most[a->buf];
  }
  for (u32 b = 0; b < f->n_bufs; b++) {
    double cap = (double)f->buf_bytes[b];
    double d = most[b] < cap ? most[b] : cap;
    for (u32 k = 0; k < f->n_acc; k++) {
      if (f->acc[k].buf == b) {
        if (f->acc[k].store) {
          in->store_bytes += d;
        } else {
          in->load_bytes += d;
        }
        break;
      }
    }
  }
}

static void cg_est_eval(CgEstForm const *f, u64 *ops, u64 *mem) {
  u64 ext[64], acc[64] = {0}, o = 0, m = 0;
  for (u32 i = 0; i < f->n_axes; i++) {
    ext[i] = kvar_extent_runtime(f->axis_ext[i]);
  }
  for (u32 t = 0; t < f->n_terms; t++) {
    u64 v = f->terms[t].coef;
    for (u32 i = 0; i < f->n_axes; i++) {
      if ((f->terms[t].axes >> i) & 1) {
        v = cg_est_mul(v, ext[i]);
      }
    }
    if (f->terms[t].buf == CG_EST_OPS) {
      o = cg_est_add(o, v);
    } else if (f->terms[t].buf < 64) {
      acc[f->terms[t].buf] = cg_est_add(acc[f->terms[t].buf], v);
    }
  }
  for (u32 k = 0; k < f->n_bufs; k++) {
    m = cg_est_add(m, acc[k] < f->buf_bytes[k] ? acc[k] : f->buf_bytes[k]);
  }
  *ops = o;
  *mem = m;
}

static CgEstForm *cg_est_build(Term root) {
  CgEst e = {0};
  e.narrow = 8;
  e.memo_cap = 1024;
  e.memo = (CgEstNode *)calloc(e.memo_cap, sizeof *e.memo);
  if (e.memo != NULL) {
    cg_est_axes(&e, root, 0);
    for (u32 i = 0; i < e.n_addrs; i++) {
      cg_est_exclude(&e, e.addrs[i], 0);
    }
    for (u32 k = 0; k < e.memo_cap; k++) {
      CgEstNode const *n = &e.memo[k];
      if (n->charged && !n->address) {
        cg_est_term(&e, n->charge, 1, CG_EST_OPS);
        if (n->floor != 0) {
          cg_est_term(&e, n->charge, n->width, CG_EST_LANES);
          cg_est_term(&e, n->charge, 1, CG_EST_FL_OPS);
        }
        if (n->floor == 2) {
          cg_est_term(&e, n->charge, n->width, CG_EST_FP_LANES);
        }
      }
    }
    cg_est_reach(&e, root, 0);
  }
  free(e.memo);
  free(e.addrs);
  CgEstForm *f = (CgEstForm *)malloc(sizeof *f + e.n_terms * sizeof(CgEstTerm) + e.n_acc * sizeof(CgEstAccess));
  if (f != NULL) {
    f->n_axes = e.n_axes;
    f->n_bufs = e.n_bufs;
    f->n_terms = e.n_terms;
    f->n_acc = e.n_acc;
    f->symbolic = 0;
    f->tc = e.tc;
    f->narrow = e.narrow;
    for (u32 i = 0; i < e.n_axes; i++) {
      f->axis_ext[i] = e.axis_ext[i];
      f->symbolic |= kvar_extent_is_var(e.axis_ext[i]) != 0;
    }
    memcpy(f->buf_bytes, e.buf_bytes, e.n_bufs * sizeof(u64));
    memcpy(f->buf_isz, e.buf_isz, e.n_bufs);
    memcpy(f->terms, e.terms, e.n_terms * sizeof(CgEstTerm));
    f->acc = (CgEstAccess *)(f->terms + e.n_terms);
    if (e.n_acc != 0) {
      memcpy(f->acc, e.acc, e.n_acc * sizeof(CgEstAccess));
    }
    cg_est_eval(f, &f->ops, &f->mem);
  }
  free(e.terms);
  free(e.acc);
  return f;
}

static CgEstForm const *cg_est_form(KernelEntry *ke) {
  if (ke->est_form == NULL || ke->est_root != ke->cached_lift.store_root) {
    free(ke->est_form);
    ke->est_form = ke->cached_lift.store_root != 0 ? cg_est_build(ke->cached_lift.store_root) : NULL;
    ke->est_root = ke->cached_lift.store_root;
  }
  return ke->est_form;
}

// A run's ops and bytes: the kernel's closed form, built once for the root
// it was taken from, at the current kvar binding.  0 for a kernel with no
// lifted DAG.
fn void cg_kernel_estimates(KernelEntry *ke, u64 *ops, u64 *mem) {
  CgEstForm const *f = cg_est_form(ke);
  if (f == NULL) {
    *ops = 0;
    *mem = 0;
  } else if (f->symbolic) {
    cg_est_eval(f, ops, mem);
  } else {
    *ops = f->ops;
    *mem = f->mem;
  }
}

// What a run must do at the current kvar binding, from the same closed form;
// 0 for a kernel with no lifted DAG.
fn int cg_kernel_floor_inputs(KernelEntry *ke, CgFloorInputs *in) {
  CgEstForm const *f = cg_est_form(ke);
  if (f == NULL) {
    memset(in, 0, sizeof *in);
    return 0;
  }
  cg_est_floor_eval(f, in);
  return 1;
}

fn u64 cg_kernel_flops(KernelEntry const *ke) {
  u64 ops = 0, mem = 0;
  if (ke != NULL) cg_kernel_estimates((KernelEntry *)ke, &ops, &mem);
  return ops;
}

// tinygrad's GlobalCounters (helpers.py:296-304), counted from start: the
// kernels run and their ops and bytes (engine/realize.py:65-67).  py's
// GlobalCounters reads them less their values at its last reset.
static u64 GC_COUNTS[3];

fn void cg_count_dispatch(u32 kid) {
  if (kid == 0 || kid >= KERNELS_NEXT) return;
  u64 ops, mem;
  cg_kernel_estimates(&KERNELS[kid], &ops, &mem);
  GC_COUNTS[0] += 1;
  GC_COUNTS[1] += ops;
  GC_COUNTS[2] += mem;
}

// A buffer copy counts as tinygrad's BufferCopy: one kernel moving its
// source's bytes (engine/realize.py:59-70).
fn void cg_count_copy(u64 nbytes) {
  GC_COUNTS[0] += 1;
  GC_COUNTS[2] += nbytes;
}

// THVM_KERNEL_PROFILE=N: arm an atexit handler the first time any
// kernel dispatch records itself.  Independent of thvm_free (which py
// only calls on explicit Thvm.close()) so a Ctrl-C / sys.exit path
// still prints the table.  atexit handlers run in LIFO order; the
// dispatch table the dumper reads (K_PROFILE + KERNELS[]) is process-
// global side data, valid right up to libc teardown.
static int  PROFILE_ATEXIT_ARMED = 0;
static u32  PROFILE_ATEXIT_TOP_N = 0;
static void cg_profile_atexit(void) {
  // Skip when the table is empty (e.g. thvm_free already ran and reset
  // K_PROFILE).  Avoids a duplicate "0 kernels" footer when both the
  // explicit thvm_free dump AND the atexit handler fire.
  for (u32 i = 1; i < KPROFILE_CAP; i++) {
    if (K_PROFILE[i].dispatch_count != 0) {
      cg_profile_dump(stderr, PROFILE_ATEXIT_TOP_N);
      return;
    }
  }
}
static void cg_profile_arm_atexit_once(void) {
  if (PROFILE_ATEXIT_ARMED) return;
  PROFILE_ATEXIT_ARMED = 1;
  char const *e = getenv("THVM_KERNEL_PROFILE");
  if (e == NULL || e[0] == '\0' || (e[0] == '0' && e[1] == '\0')) return;
  u32 n = (u32)atoi(e);
  if (n == 0) n = 20;
  PROFILE_ATEXIT_TOP_N = n;
  atexit(cg_profile_atexit);
}

// True when THVM_KERNEL_PROFILE=N (N != 0) requests a per-kernel dump.
// The Metal backend consults this to switch the batched ICB replay onto
// the one-command-buffer-per-op path, so a plain THVM_KERNEL_PROFILE run
// gets TRUE per-kernel GPU timestamps instead of wall/n_ops averages.
// Cached env read (single-threaded init path mirrors the other toggles).
int cg_profile_kernel_enabled(void) {
  static int known = 0;
  static int enabled = 0;
  if (!known) {
    char const *e = getenv("THVM_KERNEL_PROFILE");
    enabled = (e != NULL && e[0] != '\0' && !(e[0] == '0' && e[1] == '\0'));
    known = 1;
  }
  return enabled;
}

// Holds one time of `kid` against its floor (codegen/roofline.c), for the dump.
static void cg_profile_record_floor(u32 kid, u64 us) {
  if (!cg_profile_kernel_enabled()) {
    return;
  }
  KProfileSlot *s = &K_PROFILE[kid];
  double floor = cg_kernel_floor_us(&KERNELS[kid], NULL);
  double ratio = floor / ((double)us + 1.0);
  s->worst = ratio > s->worst ? ratio : s->worst;
  if (!s->timed || us < s->min_us) {
    s->timed    = 1;
    s->min_us   = us;
    s->floor_us = floor;
  }
}

void cg_profile_record(u32 kid, KDispatchKind kind, u64 elapsed_us) {
  if (kid == 0 || kid >= KPROFILE_CAP) return;
  cg_profile_arm_atexit_once();
  KProfileSlot *s = &K_PROFILE[kid];
  s->kind            = kind;
  s->dispatch_count += 1;
  s->total_us       += elapsed_us;
  // A CUDA launch returns before the kernel runs: only its GPU time
  // (cg_profile_record_gpu) has a floor.
  if (kind != KDISPATCH_CUDA_JIT) {
    cg_profile_record_floor(kid, elapsed_us);
  }
}

u32 cg_kernel_dispatch_kind(u32 kid) {
  if (kid == 0 || kid >= KPROFILE_CAP) return KDISPATCH_NONE;
  return (u32)K_PROFILE[kid].kind;
}

// Snapshot / restore the whole per-kid profile slot.  The post-capture
// isolated autotune (codegen/autotune.c) FIRES the kernel many times on
// scratch buffers; each fire calls cg_profile_record, mutating
// K_PROFILE[kid].kind -- which cg_kernel_dispatch_kind feeds into the JIT
// replay's ICB-batching decision (jit_replay_try_metal_graph_run).  If a
// benched tile variant takes a different dispatch route than the captured
// baseline, the search would leave `kind` wrong and the warm replay's
// batching would diverge from the capture's.  Snapshot before the search,
// restore after, so the search is profile-state-neutral.  An opaque blob of
// CG_PROFILE_SNAP u64s, so the caller needs no struct.
void cg_profile_snapshot(u32 kid, u64 out[CG_PROFILE_SNAP]) {
  memset(out, 0, CG_PROFILE_SNAP * sizeof(u64));
  if (kid == 0 || kid >= KPROFILE_CAP) return;
  memcpy(out, &K_PROFILE[kid], sizeof(KProfileSlot));
}

void cg_profile_restore(u32 kid, u64 const in[CG_PROFILE_SNAP]) {
  if (kid == 0 || kid >= KPROFILE_CAP) return;
  memcpy(&K_PROFILE[kid], in, sizeof(KProfileSlot));
}

fn u64 cg_kernel_dispatch_count(u32 kid) {
  if (kid == 0 || kid >= KPROFILE_CAP) return 0;
  return K_PROFILE[kid].dispatch_count;
}

fn u64 cg_kernel_total_us(u32 kid) {
  if (kid == 0 || kid >= KPROFILE_CAP) return 0;
  return K_PROFILE[kid].total_us;
}

// Record a true per-kernel GPU execution time sample (microseconds).
// Called from the Metal backend's standalone-submit path when
// THVM_METAL_PROFILE_PEROP=1.  External linkage: the .m TU calls it.
void cg_profile_record_gpu(u32 kid, u64 gpu_us) {
  if (kid == 0 || kid >= KPROFILE_CAP) return;
  KProfileSlot *s = &K_PROFILE[kid];
  s->gpu_us      += gpu_us;
  s->gpu_samples += 1;
  cg_profile_record_floor(kid, gpu_us);
}

fn u64 cg_kernel_gpu_us(u32 kid) {
  if (kid == 0 || kid >= KPROFILE_CAP) return 0;
  return K_PROFILE[kid].gpu_us;
}

fn u64 cg_kernel_gpu_samples(u32 kid) {
  if (kid == 0 || kid >= KPROFILE_CAP) return 0;
  return K_PROFILE[kid].gpu_samples;
}

// Wallclock helper -- gettimeofday / clock_gettime on macOS.
#include <sys/time.h>
u64 cg_now_us(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (u64)tv.tv_sec * 1000000 + (u64)tv.tv_usec;
}

// THVM_KERNEL_PROFILE=N dump: print the top-N kernels by total
// wall-time at thvm_free. Each line is one kid: total_us, fires,
// avg_us, dispatch route, output shape, FLOPS-per-fire estimate.
// Routed through cg_profile_dump so the .c TU calls a single hook;
// implementation lives next to the per-kid table.
//
// Route id -> short tag (mirrors KDispatchKind in thvm.h).
static char const *kdispatch_tag(KDispatchKind k) {
  switch (k) {
    case KDISPATCH_BLAS_GEMM:  return "blas_gemm";
    case KDISPATCH_JIT:        return "cpu_jit";
    case KDISPATCH_INTERPRETER:return "uop_walk";
    case KDISPATCH_METAL_TILE: return "metal";
    case KDISPATCH_METAL_OP:   return "metal_op";
    case KDISPATCH_METAL_MPS:  return "metal_mps";
    case KDISPATCH_CUDA_JIT:   return "cuda_jit";
    case KDISPATCH_CUSTOM:     return "custom";
    default:                   return "none";
  }
}

void cg_profile_dump(FILE *fp, u32 top_n) {
  if (fp == NULL) return;
  if (top_n == 0) top_n = 20;
  // Build kid-index array sorted by total_us desc. Skip kid==0.
  u32 kids[KPROFILE_CAP];
  u32 nkids = 0;
  u64 total_all = 0;
  for (u32 i = 1; i < KPROFILE_CAP; i++) {
    if (K_PROFILE[i].dispatch_count == 0) continue;
    kids[nkids++] = i;
    total_all += K_PROFILE[i].total_us;
  }
  // Simple selection sort over top_n (nkids tends to be <2000; this is
  // a one-shot at shutdown, no point pulling in qsort).
  if (top_n > nkids) top_n = nkids;
  for (u32 i = 0; i < top_n; i++) {
    u32 best = i;
    for (u32 j = i + 1; j < nkids; j++) {
      if (K_PROFILE[kids[j]].total_us > K_PROFILE[kids[best]].total_us) best = j;
    }
    u32 tmp = kids[i]; kids[i] = kids[best]; kids[best] = tmp;
  }
  fprintf(fp, "\n[thvm prof] %u kernels with samples, total_wall=%llu us\n",
          nkids, (unsigned long long)total_all);
  fprintf(fp, "[thvm prof]  kid    fires       total_us       avg_us  pct       gpu_us   avg_gpu  route       flops/fire     min_us   floor_us  floor%%  shape\n");
  for (u32 i = 0; i < top_n; i++) {
    u32 kid = kids[i];
    KProfileSlot const *s = &K_PROFILE[kid];
    KernelEntry const *ke = &KERNELS[kid];
    u64 avg = s->dispatch_count ? (s->total_us / s->dispatch_count) : 0;
    double pct = total_all ? (100.0 * (double)s->total_us / (double)total_all) : 0.0;
    u64 avg_gpu = s->gpu_samples ? (s->gpu_us / s->gpu_samples) : 0;
    char shape_buf[96];
    int n = 0;
    n += snprintf(shape_buf + n, (int)sizeof(shape_buf) - n, "[");
    for (u32 d = 0; d < ke->output_shape.ndim && d < MAX_DIM; d++) {
      n += snprintf(shape_buf + n, (int)sizeof(shape_buf) - n,
                    "%s%u", d ? "," : "", ke->output_shape.dims[d]);
    }
    snprintf(shape_buf + n, (int)sizeof(shape_buf) - n, "]");
    u64 flops = cg_kernel_flops(ke);
    // floor% is the floor over the fastest fire; a '!' marks a fire faster
    // than its floor allows.
    double eff = 100.0 * s->floor_us / ((double)s->min_us + 1.0);
    fprintf(fp, "[thvm prof] %4u %8llu %14llu %12llu %4.1f%% %12llu %9llu %-10s %11llu %10llu %10.2f %6.1f%s %s\n",
            kid,
            (unsigned long long)s->dispatch_count,
            (unsigned long long)s->total_us,
            (unsigned long long)avg,
            pct,
            (unsigned long long)s->gpu_us,
            (unsigned long long)avg_gpu,
            kdispatch_tag(s->kind),
            (unsigned long long)flops,
            (unsigned long long)s->min_us,
            s->floor_us,
            eff,
            s->worst > 1.0 ? "!" : " ",
            shape_buf);
  }
  fflush(fp);
}
