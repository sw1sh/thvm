// backend/cpu/blas_slices.c - a matrix product inside a sum, one slice of the
// output at a time.
//
// The gradient of a convolution by its input is one kernel, as in tinygrad: a sum
// over the windows that meet an element, of a sum over the output channels,
//
//   out[s, x] = SUM_win f(SUM_k A[k * lda + i] * B[s * bs + k * ldb + j])
//
// with i (which weight) and j (which output pixel) index expressions over x and
// win.  For one image s the inner sum is element (i, j) of A^T . B_s, so BLAS
// computes that matrix and the kernel left over, compiled for s = 0, reads it.  The
// kernel's own loops take up to 13 times as long, and the matrices of a whole batch
// at once more memory than the rest of a training step.

#if HAVE_BLAS

#define BLAS_SLICE_AXES   4
#define BLAS_SLICE_POINTS (1u << 16)

typedef struct {
  Term red;                       // the inner sum
  Term a, b;                      // the addresses of its operands, without a mask
  Term valid;                     // their masks, 0 without one
  Term k;                         // its RANGE
  u32  a_input, b_input;
  u32  M, N, K, lda, ldb;
  u32  n_axes;                    // the slices' RANGEs
  Term axis[BLAS_SLICE_AXES];
} BlasSliceShape;

struct CpuBlasSlices {
  CpuJitFn rest;                  // 0: the kernel does not split
  u32      a_input, b_input;
  u32      M, N, K, lda, ldb;
  u32      n_axes;
  u32      extent[BLAS_SLICE_AXES];
  u64     *stride;                // elements a step of axis i moves buffer j, the output last
};

// The conditions t is the IAND of, added to terms[].
static u32 blas_slices_conjuncts(Term t, Term *terms, u32 n, u32 cap) {
  if (term_tag(t) != TAG_UOP) return n;
  if (term_ext(t) == UOP_IAND) {
    n = blas_slices_conjuncts(heap_read(term_val(t) + 0), terms, n, cap);
    return blas_slices_conjuncts(heap_read(term_val(t) + 1), terms, n, cap);
  }
  if (n < cap) terms[n++] = t;
  return n;
}

#define BLAS_SLICE_GIVENS 32
typedef struct {
  Term cond[BLAS_SLICE_GIVENS];
  u32  n;
} BlasGivens;

static void blas_slices_give(BlasGivens *g, Term cond) {
  g->n = blas_slices_conjuncts(cond, g->cond, g->n, BLAS_SLICE_GIVENS);
}

// Values of the axes an index expression reads.
typedef struct {
  u32 id[MAX_AXES], ext[MAX_AXES], at[MAX_AXES];
  u32 n;
  u64 points;
} BlasAxes;

// Adds t's axes to `x`; 0 when it does not fit or a loop's length is not known.
static int blas_slices_add_axes(BlasAxes *x, Term t) {
  u32 ids[MAX_AXES], types[MAX_AXES], exts[MAX_AXES];
  u32 n = uop_dag_collect_axes(t, ids, types, exts, MAX_AXES);
  if (x->n == 0) x->points = 1;
  for (u32 i = 0; i < n; i++) {
    u32 j = 0;
    while (j < x->n && x->id[j] != ids[i]) j++;
    if (j < x->n) continue;
    if (x->n == MAX_AXES || kvar_extent_is_var(exts[i])) return 0;
    x->id [x->n]   = ids[i];
    x->ext[x->n++] = exts[i];
    x->points     *= exts[i];
    if (x->points > BLAS_SLICE_POINTS) return 0;
  }
  return 1;
}

static int blas_slices_share_axis(BlasAxes const *x, BlasAxes const *y) {
  for (u32 i = 0; i < x->n; i++) {
    for (u32 j = 0; j < y->n; j++) {
      if (x->id[i] == y->id[j]) return 1;
    }
  }
  return 0;
}

// Index expression t at x->at, computed as the C kernels do, INVALID a 0; 0 when
// it reads a buffer or another op.
static int blas_slices_eval(Term t, BlasAxes const *x, i64 *v) {
  i64 a = 0, b = 0, c;
  if (term_tag(t) != TAG_UOP) return 0;
  if (uop_iconst_value(t, v)) return 1;
  u64 loc = term_val(t);
  switch (term_ext(t)) {
    case UOP_INVALID:
      *v = 0;
      return 1;
    case UOP_RANGE:
      for (u32 i = 0; i < x->n; i++) {
        if (x->id[i] == uop_range_axis_id(t)) {
          *v = x->at[i];
          return 1;
        }
      }
      return 0;
    case UOP_IWHERE:
      return blas_slices_eval(heap_read(loc + 0), x, &c) && blas_slices_eval(heap_read(loc + (c ? 1 : 2)), x, v);
    case UOP_IADD: case UOP_ISUB: case UOP_IMUL: case UOP_IDIV: case UOP_IMOD: case UOP_ILT: case UOP_IAND:
      if (!blas_slices_eval(heap_read(loc + 0), x, &a) || !blas_slices_eval(heap_read(loc + 1), x, &b)) return 0;
      break;
    default:
      return 0;
  }
  switch (term_ext(t)) {
    case UOP_IADD: *v = a + b;             return 1;
    case UOP_ISUB: *v = a - b;             return 1;
    case UOP_IMUL: *v = a * b;             return 1;
    case UOP_IDIV: *v = b == 0 ? 0 : a / b; return b != 0;
    case UOP_IMOD: *v = b == 0 ? 0 : a % b; return b != 0;
    case UOP_ILT:  *v = a < b;             return 1;
    default:       *v = a & b;             return 1;
  }
}

// The terms t is the sum of, added to terms[]; UINT32_MAX when they are more than cap.
static u32 blas_slices_summands(Term t, Term *terms, u32 n, u32 cap) {
  if (term_tag(t) == TAG_UOP && term_ext(t) == UOP_IADD) {
    n = blas_slices_summands(heap_read(term_val(t) + 0), terms, n, cap);
    return n == UINT32_MAX ? n : blas_slices_summands(heap_read(term_val(t) + 1), terms, n, cap);
  }
  if (n == cap) return UINT32_MAX;
  terms[n++] = t;
  return n;
}

// 1 and *hi, the most address t reaches where the conditions g hold, if it is never
// negative.  Bounds are not enough: a window's address holds quotients that only
// its conditions together keep in a row.  So the summands that share axes are
// computed at every value of those, which are few.
static int blas_slices_most(Term t, BlasGivens const *g, i64 *hi) {
  Term terms[BLAS_SLICE_GIVENS];
  u8   done [BLAS_SLICE_GIVENS] = {0};
  u32  n = blas_slices_summands(t, terms, 0, BLAS_SLICE_GIVENS);
  i64  lo = 0;
  *hi = 0;
  if (n == UINT32_MAX) return 0;
  for (u32 first = 0; first < n; first++) {
    if (done[first]) continue;
    BlasAxes x = {0};
    Term     part[BLAS_SLICE_GIVENS], given[BLAS_SLICE_GIVENS];
    u32      n_part = 0, n_given = 0;
    if (!blas_slices_add_axes(&x, terms[first])) return 0;
    part[n_part++] = terms[first];
    for (u32 i = first + 1; i < n; i++) {
      BlasAxes y = {0};
      if (done[i]) continue;
      if (!blas_slices_add_axes(&y, terms[i])) return 0;
      if (!blas_slices_share_axis(&x, &y)) continue;
      if (!blas_slices_add_axes(&x, terms[i])) return 0;
      part[n_part++] = terms[i];
      done[i]        = 1;
      i              = first;   // the new axes may join an earlier one
    }
    for (u32 i = 0; i < g->n; i++) {
      BlasAxes y = {0}, both = x;
      if (blas_slices_add_axes(&y, g->cond[i]) && blas_slices_share_axis(&x, &y)
          && blas_slices_add_axes(&both, g->cond[i])) {
        x                = both;
        given[n_given++] = g->cond[i];
      }
    }
    i64 part_lo = INT64_MAX, part_hi = INT64_MIN;
    for (u64 p = 0; p < x.points; p++) {
      u64 rest = p;
      for (u32 i = 0; i < x.n; i++) {
        x.at[i] = (u32)(rest % x.ext[i]);
        rest   /= x.ext[i];
      }
      int holds = 1;
      i64 sum = 0, v;
      for (u32 i = 0; holds && i < n_given; i++) holds = !blas_slices_eval(given[i], &x, &v) || v != 0;
      if (!holds) continue;
      for (u32 i = 0; i < n_part; i++) {
        if (!blas_slices_eval(part[i], &x, &v)) return 0;
        sum += v;
      }
      if (sum < part_lo) part_lo = sum;
      if (sum > part_hi) part_hi = sum;
    }
    if (part_lo > part_hi) part_lo = part_hi = 0;   // never read
    lo  += part_lo;
    *hi += part_hi;
  }
  return lo >= 0;
}

// The operand of a float32 product: its input slot and address, whose mask goes
// to *valid.
static int blas_slices_operand(Term t, KernelEntry const *ke, u32 *input, Term *addr, Term *valid) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_INDEX_E) return 0;
  Term buf = heap_read(term_val(t) + 0);
  if (term_tag(buf) != TAG_UOP || term_ext(buf) != UOP_BUFFER || uop_buffer_dtype(buf) != DT_FP32) return 0;
  u32 inst = uop_buffer_inst_get(buf);
  if (inst == 0 || inst > ke->n_inputs) return 0;
  *input = inst - 1;
  *addr  = heap_read(term_val(t) + 1);
  if (term_ext(*addr) == UOP_IWHERE && uop_is_invalid(heap_read(term_val(*addr) + 2))) {
    Term cond = heap_read(term_val(*addr) + 0);
    *valid = *valid == 0 ? cond : uop_int_binary(UOP_IAND, *valid, cond);
    *addr  = heap_read(term_val(*addr) + 1);
  }
  return 1;
}

// SUM_k of a product of two loads.
static int blas_slices_is_product(Term t) {
  if (term_ext(t) != UOP_REDUCE || uop_reduce_kind(t) != REDUCE_SUM || !uop_reduce_is_ranged(t)
      || uop_reduce_n_axes(t) != 1) {
    return 0;
  }
  Term mul = uop_reduce_src(t);
  return term_tag(mul) == TAG_UOP && term_ext(mul) == UOP_MUL
      && term_tag(heap_read(term_val(mul) + 0)) == TAG_UOP && term_ext(heap_read(term_val(mul) + 0)) == UOP_INDEX_E
      && term_tag(heap_read(term_val(mul) + 1)) == TAG_UOP && term_ext(heap_read(term_val(mul) + 1)) == UOP_INDEX_E;
}

// The one product sum of `t`, else 0.
static Term blas_slices_find(Term t) {
  UOpWalk w = {0};
  Term    red = 0;
  u32     n = 0;
  uop_walk_push(&w, t);
  while ((t = uop_walk_pop(&w)) != 0) {
    if (blas_slices_is_product(t)) {
      red = t;
      n++;
      continue;
    }
    if (term_ext(t) == UOP_INDEX_E) continue;
    if (term_ext(t) == UOP_OPT) n = 2;   // the kernel has other plans for its axes
    for (u32 i = 0, ns = uop_src_count(t); i < ns; i++) uop_walk_push(&w, uop_src_at(t, i));
  }
  uop_walk_free(&w);
  return n == 1 ? red : 0;
}

// 1 iff `red` lies in another reduce of `t`; g collects the conditions under which
// `t` reads it.  A value that reaches it two ways gives none below that point.
static int blas_slices_nested(Term t, Term red, BlasGivens *g) {
  int nested = 0;
  while (t != red) {
    Term next = 0;
    u32  at = 0, n = 0;
    for (u32 i = 0, ns = uop_src_count(t); i < ns; i++) {
      Term s = uop_src_at(t, i);
      if (term_tag(s) == TAG_UOP && (s == red || blas_slices_find(s) == red)) {
        next = s;
        at   = i;
        n++;
      }
    }
    if (n != 1) return 0;
    if (term_ext(t) == UOP_REDUCE) nested = 1;
    if (term_ext(t) == UOP_IWHERE && at == 1) blas_slices_give(g, uop_src_at(t, 0));
    t = next;
  }
  return nested;
}

// The steps of axis `aid` in every buffer of the kernel, the output's last; 0
// unless the axis enters each address linearly, each buffer's by one step, and
// nothing else.
static int blas_slices_strides(KernelEntry const *ke, Term store, u32 aid, u64 *stride) {
  u32 out = ke->n_inputs;
  i64 c;
  for (u32 i = 0; i <= out; i++) stride[i] = UINT64_MAX;
  if (!rmu_axis_affine_coeff(heap_read(term_val(store) + 1), aid, &c) || c <= 0) return 0;
  stride[out] = (u64)c;
  UOpWalk w  = {0};
  int     ok = 1;
  Term    t;
  uop_walk_push(&w, heap_read(term_val(store) + 2));
  while (ok && (t = uop_walk_pop(&w)) != 0) {
    if (term_ext(t) == UOP_RANGE) {
      ok = uop_range_axis_id(t) != aid;
      continue;
    }
    if (term_ext(t) == UOP_INDEX_E) {
      Term buf  = heap_read(term_val(t) + 0), addr = heap_read(term_val(t) + 1);
      u32  inst = uop_buffer_inst_get(buf);
      if (term_ext(addr) == UOP_IWHERE && uop_is_invalid(heap_read(term_val(addr) + 2))) {
        uop_walk_push(&w, heap_read(term_val(addr) + 0));
        addr = heap_read(term_val(addr) + 1);
      }
      ok = inst != 0 && inst <= out && rmu_axis_affine_coeff(addr, aid, &c) && c >= 0
           && (stride[inst - 1] == UINT64_MAX || stride[inst - 1] == (u64)c);
      if (ok) stride[inst - 1] = (u64)c;
      continue;
    }
    for (u32 i = 0, ns = uop_src_count(t); i < ns; i++) uop_walk_push(&w, uop_src_at(t, i));
  }
  uop_walk_free(&w);
  for (u32 i = 0; i < out; i++) {
    if (stride[i] == UINT64_MAX) stride[i] = 0;
  }
  return ok;
}

// The address without the axes from[], a loop's first step each.
static Term blas_slices_at_zero(Term t, Term const *from, u32 n) {
  Term zero[BLAS_SLICE_AXES + 1];
  for (u32 i = 0; i < n; i++) zero[i] = uop_const(DT_INT32, 0);
  return uop_substitute(t, from, zero, n);
}

static int blas_slices_shape(KernelEntry const *ke, BlasSliceShape *s) {
  Term store = ke->cached_lift.store_root;
  memset(s, 0, sizeof *s);
  if (store == 0 || term_tag(store) != TAG_UOP || term_ext(store) != UOP_STORE || ke->n_inputs < 2) return 0;
  Term       value = heap_read(term_val(store) + 2);
  BlasGivens g     = {0};
  if (term_tag(value) != TAG_UOP || (s->red = blas_slices_find(value)) == 0
      || !blas_slices_nested(value, s->red, &g)) {
    return 0;
  }
  Term mul = uop_reduce_src(s->red);
  if (!blas_slices_operand(heap_read(term_val(mul) + 0), ke, &s->a_input, &s->a, &s->valid)
      || !blas_slices_operand(heap_read(term_val(mul) + 1), ke, &s->b_input, &s->b, &s->valid)) {
    return 0;
  }
  if (s->valid != 0) blas_slices_give(&g, s->valid);
  s->k = uop_reduce_range(s->red, 0);
  s->K = uop_range_extent(s->k);
  u32 kid = uop_range_axis_id(s->k);
  i64 a_k, b_k;
  if (s->K < 2 || kvar_extent_is_var(s->K) || (s->valid != 0 && rmu_term_refs_axis(s->valid, kid))
      || !rmu_axis_affine_coeff(s->a, kid, &a_k) || !rmu_axis_affine_coeff(s->b, kid, &b_k)
      || a_k <= 0 || b_k <= 0 || a_k > INT32_MAX || b_k > INT32_MAX) {
    return 0;
  }

  // The slices: the axes of the output that step over whole matrices in B, or in A;
  // none for one image, whose product is one matrix.
  u32  ids[MAX_AXES], types[MAX_AXES], exts[MAX_AXES];
  u32  n   = uop_dag_collect_axes(store, ids, types, exts, MAX_AXES);
  u64 *str = (u64 *)malloc((ke->n_inputs + 1) * sizeof *str);
  double loops = 1;
  int    swap  = 0;
  if (str == NULL) return 0;
  for (u32 pass = 0; pass < 2 && s->n_axes == 0; pass++) {
    for (u32 i = 0; i < n; i++) {
      if (types[i] != KAX_LOOP || kvar_extent_is_var(exts[i]) || s->n_axes == BLAS_SLICE_AXES
          || !blas_slices_strides(ke, store, ids[i], str)
          || str[pass == 0 ? s->b_input : s->a_input] < (u64)(pass == 0 ? b_k : a_k) * s->K) {
        continue;
      }
      swap                 = (int)pass;
      s->axis[s->n_axes++] = uop_range(ids[i], KAX_LOOP, exts[i]);
    }
  }
  free(str);
  if (swap) {
    Term t = s->a;    s->a = s->b;             s->b = t;
    u32  u = s->a_input; s->a_input = s->b_input; s->b_input = u;
    i64  c = a_k;     a_k = b_k;               b_k = c;
  }
  for (u32 i = 0; i < n; i++) {
    int slice = ids[i] == kid;
    for (u32 j = 0; j < s->n_axes; j++) slice |= uop_range_axis_id(s->axis[j]) == ids[i];
    if (!slice) loops *= exts[i];
  }

  // What is left of each address says which column of its matrix is read.
  Term from[BLAS_SLICE_AXES + 1];
  memcpy(from, s->axis, sizeof s->axis);
  from[s->n_axes] = s->k;
  s->a = blas_slices_at_zero(s->a, from, s->n_axes + 1);
  s->b = blas_slices_at_zero(s->b, from, s->n_axes + 1);
  i64 a_hi, b_hi;
  if (!blas_slices_most(s->a, &g, &a_hi) || !blas_slices_most(s->b, &g, &b_hi) || a_hi >= a_k || b_hi >= b_k) {
    return 0;
  }
  s->M   = (u32)a_hi + 1;
  s->N   = (u32)b_hi + 1;
  s->lda = (u32)a_k;
  s->ldb = (u32)b_k;
  // Not a matrix whose elements the sum mostly does not read.
  return s->M > 1 && s->N > 1 && (double)s->M * s->N <= loops && (u64)s->M * s->N <= (u64)1 << 28;
}

// The kernel for the first slice, with the product sum read from one more input.
static Term blas_slices_rest(KernelEntry const *ke, BlasSliceShape const *s) {
  Term store = ke->cached_lift.store_root;
  u32  numel = s->M * s->N;
  Term buf   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &numel, ke->n_inputs + 1);
  Term at    = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, s->a, uop_index_const(s->N)), s->b);
  Term from[BLAS_SLICE_AXES + 1], to[BLAS_SLICE_AXES + 1];
  for (u32 i = 0; i < s->n_axes; i++) {
    from[i] = s->axis[i];
    to[i]   = uop_const(DT_INT32, 0);
  }
  from[s->n_axes] = s->red;
  to[s->n_axes]   = uop_index_e(buf, at);
  if (s->valid != 0) {
    to[s->n_axes] = uop_iwhere(uop_substitute(s->valid, from, to, s->n_axes), to[s->n_axes], uop_invalid());
  }
  return uop_dag_renumber_axes(
      uop_store(heap_read(term_val(store) + 0),
                uop_substitute(heap_read(term_val(store) + 1), from, to, s->n_axes + 1),
                uop_substitute(heap_read(term_val(store) + 2), from, to, s->n_axes + 1)));
}

fn void cpu_blas_slices_free(struct CpuBlasSlices *s) {
  if (s != NULL) free(s->stride);
  free(s);
}

// The C source of what is left of ke, or NULL when it does not split.
static char *cpu_blas_slices_src(KernelEntry const *ke) {
  BlasSliceShape s;
  return blas_slices_shape(ke, &s) ? cpu_jit_render_root(blas_slices_rest(ke, &s)) : NULL;
}

// ke's split, built once for each root.
static struct CpuBlasSlices const *blas_slices_of(KernelEntry *ke) {
  if (ke->blas_slices != NULL && ke->blas_slices_root == ke->cached_lift.store_root) return ke->blas_slices;
  cpu_blas_slices_free(ke->blas_slices);
  struct CpuBlasSlices *f = (struct CpuBlasSlices *)calloc(1, sizeof *f);
  ke->blas_slices      = f;
  ke->blas_slices_root = ke->cached_lift.store_root;
  BlasSliceShape s;
  if (f == NULL || !blas_slices_shape(ke, &s)) return f;
  f->a_input = s.a_input;
  f->b_input = s.b_input;
  f->M       = s.M;
  f->N       = s.N;
  f->K       = s.K;
  f->lda     = s.lda;
  f->ldb     = s.ldb;
  f->n_axes  = s.n_axes;
  f->stride  = (u64 *)calloc((size_t)(s.n_axes + 1) * (ke->n_inputs + 1), sizeof(u64));
  if (f->stride == NULL) return f;
  for (u32 i = 0; i < s.n_axes; i++) {
    f->extent[i] = uop_range_extent(s.axis[i]);
    (void)blas_slices_strides(ke, ke->cached_lift.store_root, uop_range_axis_id(s.axis[i]),
                              f->stride + (size_t)i * (ke->n_inputs + 1));
  }
  char *src = cpu_jit_render_root(blas_slices_rest(ke, &s));
  if (src == NULL) return f;
  u64         key  = cpu_src_hash(src);
  CpuJitSlot *slot = cpu_jit_find_slot(key);
  f->rest = slot != NULL && slot->func != NULL ? slot->func : cpu_jit_build(ke, key, src);
  free(src);
  return f;
}

static int blas_slices_takes(KernelEntry const *ke) {
  BlasSliceShape s;
  return !cpu_jit_walker_only() && cpu_jit_eligible(ke) && blas_slices_shape(ke, &s);
}

// 1 iff the last slice's matrix in input i, K rows of `cols` elements `ld` apart,
// ends inside its buffer: BLAS reads all of it, and the bound on `cols` may be loose.
static int blas_slices_inside(KernelEntry const *ke, struct CpuBlasSlices const *f, u32 buf_id, u32 i, u32 ld, u32 cols) {
  u64 end = (u64)(f->K - 1) * ld + cols;
  for (u32 a = 0; a < f->n_axes; a++) end += f->stride[(size_t)a * (ke->n_inputs + 1) + i] * (f->extent[a] - 1);
  return end * sizeof(float) <= cpu_buf_nbytes(buf_id);
}

static int blas_try_slices(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  if (cpu_jit_walker_only() || !cpu_jit_eligible(ke)) return 0;
  struct CpuBlasSlices const *f = blas_slices_of(ke);
  if (f == NULL || f->rest == NULL
      || !blas_slices_inside(ke, f, in_buf_ids[f->a_input], f->a_input, f->lda, f->M)
      || !blas_slices_inside(ke, f, in_buf_ids[f->b_input], f->b_input, f->ldb, f->N)) {
    return 0;
  }
  u32         ni  = ke->n_inputs;
  float      *mat = (float *)malloc((size_t)f->M * f->N * sizeof(float));
  void const *ins [ni + 1];
  unsigned    nums[ni + 1];
  unsigned    kvar_vals[KVAR_USED_CAP];
  if (mat == NULL) return 0;
  cpu_jit_kvar_vals(ke, kvar_vals);
  for (u32 i = 0; i < ni; i++) nums[i] = ke->input_numels[i];
  nums[ni] = f->M * f->N;
  ins [ni] = mat;
  u32 step[BLAS_SLICE_AXES] = {0}, axis;
  do {
    u64 off[ni + 1];
    for (u32 j = 0; j <= ni; j++) {
      off[j] = 0;
      for (u32 a = 0; a < f->n_axes; a++) off[j] += f->stride[(size_t)a * (ni + 1) + j] * step[a];
    }
    for (u32 j = 0; j < ni; j++) {
      ins[j] = (char const *)CPU_BUFS[in_buf_ids[j]].data + off[j] * dtype_itemsize(ke->input_dtypes[j]);
    }
    cblas_sgemm(CblasRowMajor, CblasTrans, CblasNoTrans, (int)f->M, (int)f->N, (int)f->K,
                1.0f, (float const *)ins[f->a_input], (int)f->lda,
                      (float const *)ins[f->b_input], (int)f->ldb,
                0.0f, mat, (int)f->N);
    f->rest((char *)CPU_BUFS[out_buf_id].data + off[ni] * dtype_itemsize(ke->output_dtype), ins,
          (unsigned)ke->output_numel, nums, kvar_vals);
    for (axis = 0; axis < f->n_axes && ++step[axis] == f->extent[axis]; axis++) step[axis] = 0;
  } while (axis < f->n_axes);
  free(mat);
  return 1;
}

#else  // !HAVE_BLAS

fn void      cpu_blas_slices_free(struct CpuBlasSlices *s) { free(s); }
static char *cpu_blas_slices_src (KernelEntry const *ke)   { (void)ke; return NULL; }

#endif
