// backend/cpu/blas_slices.c - a matrix product inside a kernel, one slice of the
// output at a time, with BLAS.
//
// Two forms.  A sum of products of two loads,
//
//   out[s, m, n] = f(SUM_q SUM_k A[s, q, m, k] * B[s, q, k, n])
//
// each of m, n and k several axes, and each operand read through any linear address
// under conditions that compare linear ones: a convolution and its weight gradient,
// with any padding, stride, dilation and groups.  An operand that is a matrix in its
// buffer is read there; the windows of an image are copied to one first, by a table
// of the runs they are made of.
//
// And a sum over windows of such a sum, a convolution's data gradient,
//
//   out[s, x] = SUM_win f(SUM_k A[k * lda + i] * B[s * bs + k * ldb + j])
//
// with i (which weight) and j (which output pixel) index expressions over x and win.
//
// BLAS computes the matrix of one slice s, into the output or else into a scratch
// array that the kernel left over, compiled for s = 0, reads.  The kernel's own loops
// take up to 13 times as long, and the matrices of a whole batch at once more memory
// than the rest of a training step.
//
// Matrices of fp16 or bf16 are decoded to floats, as a kernel's loads are, a slice at a
// time; the kernel left over rounds the float product it reads.

#if HAVE_BLAS

#define BLAS_SLICE_AXES   4
#define BLAS_SLICE_POINTS (1u << 16)
#define BLAS_SLICE_GIVENS 32
#define BLAS_SLICE_CONDS  8
#define BLAS_SLICE_MIN    8u             // a product that needs a copy has no shorter side,
                                         // and any other at least as many multiplications
#define BLAS_SLICE_NUMEL  ((u64)1 << 28) // elements of a scratch array
#define BLAS_SLICE_COPY   ((u64)1 << 20) // elements of an operand's copy to aim for,
#define BLAS_SLICE_SIDE   64u            // but not with a shorter side than this
#define BLAS_SLICE_EACH   8u             // products whose results are written together

// base + SUM_i step[i] * (axis id[i])
typedef struct {
  u32 n;
  u32 id  [MAX_AXES];
  i64 step[MAX_AXES];
  i64 base;
} BlasLinear;

// Axes in the order a matrix index counts them, the slowest first.
typedef struct {
  u32 n;
  u32 id [MAX_AXES];
  u32 ext[MAX_AXES];
} BlasList;

// One operand of the product: a matrix with the summed axes along its rows, or down
// its columns (k_outer).
typedef struct {
  u32        input;
  BlasLinear addr;
  u32        n_conds;                    // read where each is positive, else 0
  BlasLinear cond[BLAS_SLICE_CONDS];
  int        copied, k_outer;
  u32        ld;
  BlasList   copy;                       // the axes of the copy
} BlasOperand;

typedef struct {
  u32         dtype;                     // of the operands
  Term        red;                       // the product's sum
  Term        at;                        // the element of the matrix it is
  Term        valid;                     // the condition to read it under, or 0
  BlasOperand a, b;
  BlasLinear  out;                       // the output's address
  int         whole;                     // the kernel stores the product as it is
  u32         M, N, K;
  u32         ldc;                       // the matrix is the output's; 0: the rest reads it
  u32         n_axes;                    // the slices' RANGEs, of which a slice
  Term        axis [BLAS_SLICE_AXES];    // takes `block` steps together
  u32         block[BLAS_SLICE_AXES];
  u32         each;                      // products a slice holds, one for each step of
  u32         each_axis;                 // axis[each_axis] in its block
  BlasList    sums;                      // the axes q
} BlasSliceShape;

// len elements of a copy: those from lo to hi are read `step` apart from `from`
// on, the others are 0.
typedef struct {
  i64 from;
  u32 lo, hi;
} BlasRow;

typedef struct {
  u32      input;
  i64      offset;
  int      k_outer;
  u32      ld;
  BlasRow *row;                          // 0: BLAS reads the buffer
  u32      n_rows, len;
  i64      step;
  i64      sum_step[BLAS_SLICE_AXES];
} BlasMatrix;

struct CpuBlasSlices {
  int        takes;
  u32        dtype;                      // of the operands
  CpuJitFn   rest;                       // 0: the product is the output
  BlasMatrix a, b;
  u32        M, N, K, ldc;
  i64        out;
  u32        n_axes, n_sums, each;
  i64        each_step[2];               // elements from one product's matrices to the next's
  u32        extent[BLAS_SLICE_AXES], sum_extent[BLAS_SLICE_AXES];
  u64       *stride;                     // elements a step of axis i moves buffer j, the output last
};

// The conditions t is the IAND of, added to terms[] once each.
static u32 blas_slices_conjuncts(Term t, Term *terms, u32 n, u32 cap) {
  if (term_tag(t) != TAG_UOP) return n;
  if (term_ext(t) == UOP_IAND) {
    n = blas_slices_conjuncts(heap_read(term_val(t) + 0), terms, n, cap);
    return blas_slices_conjuncts(heap_read(term_val(t) + 1), terms, n, cap);
  }
  for (u32 i = 0; i < n; i++) {
    if (terms[i] == t) return n;
  }
  if (n < cap) terms[n++] = t;
  return n;
}

typedef struct {
  Term cond[BLAS_SLICE_GIVENS];
  u32  n;
} BlasGivens;

static void blas_slices_give(BlasGivens *g, Term cond) {
  g->n = blas_slices_conjuncts(cond, g->cond, g->n, BLAS_SLICE_GIVENS);
}

// A 16-bit float, which BLAS multiplies as a float decoded to a copy.
static int blas_is_half(u32 dt) {
  return dt == DT_FP16 || dt == DT_BF16;
}

static u32 blas_product_dtype(u32 dt) {
  return blas_is_half(dt) ? DT_FP32 : dt;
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

// One of the operands of a product, both of the dtype *dtype (0: not known yet): its
// input slot and address, whose mask goes to *valid.
static int blas_slices_operand(Term t, KernelEntry const *ke, u32 *dtype, u32 *input, Term *addr, Term *valid) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_INDEX_E) return 0;
  Term buf = heap_read(term_val(t) + 0);
  if (term_tag(buf) != TAG_UOP || term_ext(buf) != UOP_BUFFER) return 0;
  u32 inst = uop_buffer_inst_get(buf), dt = uop_buffer_dtype(buf);
  u32 in = blas_product_dtype(dt);
  if (inst == 0 || inst > ke->n_inputs || (in != DT_FP32 && in != DT_FP64) || (*dtype != 0 && *dtype != dt)) return 0;
  *dtype = dt;
  *input = inst - 1;
  *addr  = heap_read(term_val(t) + 1);
  if (term_ext(*addr) == UOP_IWHERE && uop_is_invalid(heap_read(term_val(*addr) + 2))) {
    Term cond = heap_read(term_val(*addr) + 0);
    *valid = *valid == 0 ? cond : uop_int_binary(UOP_IAND, *valid, cond);
    *addr  = heap_read(term_val(*addr) + 1);
  }
  return 1;
}

// The load of a padded value: t without the conditions that give 0 beside it, which are
// added to cond[], and without a cast of a 16-bit float to the float BLAS decodes it to.
static Term blas_slices_load(Term t, Term *cond, u32 *n, u32 cap) {
  while (term_tag(t) == TAG_UOP) {
    if (term_ext(t) == UOP_IWHERE && rmu_row_is_zero(heap_read(term_val(t) + 2))) {
      *n = blas_slices_conjuncts(heap_read(term_val(t) + 0), cond, *n, cap);
      t  = heap_read(term_val(t) + 1);
    } else if (term_ext(t) == UOP_CAST && (u32)term_val(heap_read(term_val(t) + 1)) == DT_FP32
               && blas_is_half(rmu_dtype_of(heap_read(term_val(t) + 0)))) {
      t = heap_read(term_val(t) + 0);
    } else {
      break;
    }
  }
  return term_tag(t) == TAG_UOP && term_ext(t) == UOP_INDEX_E ? t : 0;
}

// A sum of a product of two loads.
static int blas_slices_is_product(Term t) {
  if (term_ext(t) != UOP_REDUCE || uop_reduce_kind(t) != REDUCE_SUM || !uop_reduce_is_ranged(t)) return 0;
  Term mul = uop_reduce_src(t);
  u32  n   = 0;
  return term_tag(mul) == TAG_UOP && term_ext(mul) == UOP_MUL
      && blas_slices_load(heap_read(term_val(mul) + 0), NULL, &n, 0) != 0
      && blas_slices_load(heap_read(term_val(mul) + 1), NULL, &n, 0) != 0;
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

// The data gradient's form: `red`, over one axis, inside another sum.
static int blas_nested_shape(KernelEntry const *ke, Term store, BlasSliceShape *s) {
  Term       value = heap_read(term_val(store) + 2), mul = uop_reduce_src(s->red), a, b;
  BlasGivens g     = {0};
  if (uop_reduce_n_axes(s->red) != 1 || !blas_slices_nested(value, s->red, &g)
      || !blas_slices_operand(heap_read(term_val(mul) + 0), ke, &s->dtype, &s->a.input, &a, &s->valid)
      || !blas_slices_operand(heap_read(term_val(mul) + 1), ke, &s->dtype, &s->b.input, &b, &s->valid)) {
    return 0;
  }
  if (s->valid != 0) blas_slices_give(&g, s->valid);
  Term k   = uop_reduce_range(s->red, 0);
  u32  kid = uop_range_axis_id(k);
  i64  a_k, b_k;
  s->K = uop_range_extent(k);
  if (s->K < 2 || kvar_extent_is_var(s->K) || (s->valid != 0 && rmu_term_refs_axis(s->valid, kid))
      || !rmu_axis_affine_coeff(a, kid, &a_k) || !rmu_axis_affine_coeff(b, kid, &b_k)
      || a_k <= 0 || b_k <= 0 || a_k > INT32_MAX || b_k > INT32_MAX) {
    return 0;
  }

  // The slices: the axes of the output that step over whole matrices in B, or in A;
  // none for one image, whose product is one matrix.
  u32    ids[MAX_AXES], types[MAX_AXES], exts[MAX_AXES];
  u32    n     = uop_dag_collect_axes(store, ids, types, exts, MAX_AXES);
  u64    str[ke->n_inputs + 1];
  double loops = 1;
  int    swap  = 0;
  for (u32 pass = 0; pass < 2 && s->n_axes == 0; pass++) {
    for (u32 i = 0; i < n; i++) {
      if (types[i] != KAX_LOOP || kvar_extent_is_var(exts[i]) || s->n_axes == BLAS_SLICE_AXES
          || !blas_slices_strides(ke, store, ids[i], str)
          || str[pass == 0 ? s->b.input : s->a.input] < (u64)(pass == 0 ? b_k : a_k) * s->K) {
        continue;
      }
      swap                 = (int)pass;
      s->block[s->n_axes]  = 1;
      s->axis[s->n_axes++] = uop_range(ids[i], KAX_LOOP, exts[i]);
    }
  }
  if (swap) {
    Term t = a;          a = b;                   b = t;
    u32  u = s->a.input; s->a.input = s->b.input; s->b.input = u;
    i64  c = a_k;        a_k = b_k;               b_k = c;
  }
  for (u32 i = 0; i < n; i++) {
    int slice = ids[i] == kid;
    for (u32 j = 0; j < s->n_axes; j++) slice |= uop_range_axis_id(s->axis[j]) == ids[i];
    if (!slice) loops *= exts[i];
  }

  // What is left of each address says which column of its matrix is read.
  Term from[BLAS_SLICE_AXES + 1];
  memcpy(from, s->axis, sizeof s->axis);
  from[s->n_axes] = k;
  a = blas_slices_at_zero(a, from, s->n_axes + 1);
  b = blas_slices_at_zero(b, from, s->n_axes + 1);
  i64 a_hi, b_hi;
  if (!blas_slices_most(a, &g, &a_hi) || !blas_slices_most(b, &g, &b_hi) || a_hi >= a_k || b_hi >= b_k) {
    return 0;
  }
  s->M         = (u32)a_hi + 1;
  s->N         = (u32)b_hi + 1;
  s->a.ld      = (u32)a_k;
  s->b.ld      = (u32)b_k;
  s->a.k_outer = s->b.k_outer = 1;
  s->at        = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, a, uop_index_const(s->N)), b);
  // Not a matrix whose elements the sum mostly does not read.
  return s->M > 1 && s->N > 1 && (double)s->M * s->N <= loops;
}

// step * (num / div), or step * (num % div) with `mod`: half of what a reshape makes of
// an axis.
typedef struct {
  Term num;
  i64  div, step;
  int  mod;
} BlasHalf;

typedef struct {
  u32      n;
  BlasHalf at[MAX_AXES];
} BlasHalves;

// Adds scale * t to f, INVALID anything; 0 when t is not linear in its axes.  A quotient
// or a remainder waits in h for its other half: s * (x % d) + s * d * (x / d) is s * x
// (tinygrad's fold_add_divmod_recombine, uop/symbolic.py:43-58, which index_simplify
// cannot apply under an IMUL).
static int blas_linear_add(BlasLinear *f, BlasHalves *h, Term t, i64 scale) {
  i64 c;
  if (term_tag(t) != TAG_UOP) return 0;
  if (uop_iconst_value(t, &c)) {
    f->base += scale * c;
    return 1;
  }
  u64 loc = term_val(t);
  switch (term_ext(t)) {
    case UOP_RANGE: {
      u32 i = 0;
      while (i < f->n && f->id[i] != uop_range_axis_id(t)) i++;
      if (i == MAX_AXES) return 0;
      if (i == f->n) {
        f->id  [i] = uop_range_axis_id(t);
        f->step[i] = 0;
        f->n++;
      }
      f->step[i] += scale;
      return 1;
    }
    case UOP_IADD:
      return blas_linear_add(f, h, heap_read(loc + 0), scale) && blas_linear_add(f, h, heap_read(loc + 1), scale);
    case UOP_ISUB:
      return blas_linear_add(f, h, heap_read(loc + 0), scale) && blas_linear_add(f, h, heap_read(loc + 1), -scale);
    case UOP_IMUL:
      if (uop_iconst_value(heap_read(loc + 0), &c)) return blas_linear_add(f, h, heap_read(loc + 1), scale * c);
      return uop_iconst_value(heap_read(loc + 1), &c) && blas_linear_add(f, h, heap_read(loc + 0), scale * c);
    case UOP_IWHERE:
      return uop_is_invalid(heap_read(loc + 2)) && blas_linear_add(f, h, heap_read(loc + 1), scale);
    case UOP_IDIV: case UOP_IMOD: {
      BlasHalf x = { .num = heap_read(loc + 0), .step = scale, .mod = term_ext(t) == UOP_IMOD };
      if (!uop_iconst_value(heap_read(loc + 1), &x.div) || x.div <= 0) return 0;
      for (u32 i = 0; i < h->n; i++) {
        BlasHalf y = h->at[i];
        i64      s = x.mod ? x.step : y.step;
        if (y.num != x.num || y.div != x.div || y.mod == x.mod || s * x.div != (x.mod ? y.step : x.step)) continue;
        h->at[i] = h->at[--h->n];
        return blas_linear_add(f, h, x.num, s);
      }
      if (h->n == MAX_AXES) return 0;
      h->at[h->n++] = x;
      return 1;
    }
    default:
      return 0;
  }
}

static int blas_linear_of(BlasLinear *f, Term t) {
  BlasHalves h = {0};
  return blas_linear_add(f, &h, t, 1) && h.n == 0;
}

static i64 blas_linear_step(BlasLinear const *f, u32 id) {
  for (u32 i = 0; i < f->n; i++) {
    if (f->id[i] == id) return f->step[i];
  }
  return 0;
}

static void blas_list_push(BlasList *l, u32 id, u32 ext) {
  l->id [l->n]   = id;
  l->ext[l->n++] = ext;
}

static void blas_list_drop_first(BlasList *l) {
  l->n--;
  memmove(l->id,  l->id  + 1, l->n * sizeof l->id [0]);
  memmove(l->ext, l->ext + 1, l->n * sizeof l->ext[0]);
}

static u64 blas_list_size(BlasList const *l) {
  u64 n = 1;
  for (u32 i = 0; i < l->n; i++) n *= l->ext[i];
  return n;
}

// The size of the last axis's step in f.
static i64 blas_list_last_step(BlasList const *l, BlasLinear const *f) {
  return llabs(blas_linear_step(f, l->id[l->n - 1]));
}

// Orders the axes by the size of their steps in f, the largest first.
static void blas_list_sort(BlasList *l, BlasLinear const *f) {
  for (u32 i = 1; i < l->n; i++) {
    u32 id = l->id[i], ext = l->ext[i], j = i;
    i64 step = llabs(blas_linear_step(f, id));
    for (; j > 0 && llabs(blas_linear_step(f, l->id[j - 1])) < step; j--) {
      l->id [j] = l->id [j - 1];
      l->ext[j] = l->ext[j - 1];
    }
    l->id [j] = id;
    l->ext[j] = ext;
  }
}

// at + scale * the element the axes of `l` count to, one term an axis: from a product of a
// sum uop_simplify_ranges cannot tell that two loops are one.
static Term blas_list_index(Term at, BlasList const *l, u64 scale) {
  u64 step = scale * blas_list_size(l);
  for (u32 i = 0; i < l->n; i++) {
    step /= l->ext[i];
    at    = uop_int_binary(UOP_IADD, at, uop_int_binary(UOP_IMUL, uop_range(l->id[i], KAX_LOOP, l->ext[i]),
                                                        uop_index_const(step)));
  }
  return at;
}

// 1 iff f runs through `inner` element by element and through `outer` *ld at a time.
static int blas_linear_is_matrix(BlasLinear const *f, BlasList const *outer, BlasList const *inner, u32 *ld) {
  i64 step = 1;
  for (u32 i = inner->n; i-- > 0; step *= inner->ext[i]) {
    if (blas_linear_step(f, inner->id[i]) != step) return 0;
  }
  if (outer->n != 0) {
    i64 row = blas_linear_step(f, outer->id[outer->n - 1]);
    if (row < step || row > INT32_MAX) return 0;
    step = row;
  }
  *ld = (u32)step;
  for (u32 i = outer->n; i-- > 0; step *= outer->ext[i]) {
    if (blas_linear_step(f, outer->id[i]) != step) return 0;
  }
  return 1;
}

static int blas_operand_reads(BlasOperand const *o, u32 id) {
  int reads = blas_linear_step(&o->addr, id) != 0;
  for (u32 i = 0; i < o->n_conds; i++) reads |= blas_linear_step(&o->cond[i], id) != 0;
  return reads;
}

static int blas_operand_linear(Term t, KernelEntry const *ke, u32 *dtype, BlasOperand *o) {
  Term addr, unused = 0, cond[BLAS_SLICE_CONDS];
  u32  n = 0;
  if ((t = blas_slices_load(t, cond, &n, BLAS_SLICE_CONDS)) == 0) return 0;
  // An address INVALID under a condition is one not to read.
  UOpWalk w = {0};
  Term    at;
  uop_walk_push(&w, heap_read(term_val(t) + 1));
  while ((at = uop_walk_pop(&w)) != 0) {
    if (term_ext(at) == UOP_IWHERE) n = blas_slices_conjuncts(heap_read(term_val(at) + 0), cond, n, BLAS_SLICE_CONDS);
    for (u32 i = 0, ns = uop_src_count(at); i < ns; i++) uop_walk_push(&w, uop_src_at(at, i));
  }
  uop_walk_free(&w);
  if (n == BLAS_SLICE_CONDS || !blas_slices_operand(t, ke, dtype, &o->input, &addr, &unused)   // there may be more
      || !blas_linear_of(&o->addr, addr)) {
    return 0;
  }
  o->n_conds = n;
  for (u32 i = 0; i < n; i++) {
    BlasHalves h = {0};
    if (term_tag(cond[i]) != TAG_UOP || term_ext(cond[i]) != UOP_ILT
        || !blas_linear_add(&o->cond[i], &h, heap_read(term_val(cond[i]) + 1), 1)
        || !blas_linear_add(&o->cond[i], &h, heap_read(term_val(cond[i]) + 0), -1) || h.n != 0) {
      return 0;
    }
  }
  return 1;
}

// How BLAS gets the operand, `f` its axes that are not summed: from its buffer, or
// from a copy whose rows run through the buffer, along the longer of two such axes.
static u32 blas_operand_place(BlasOperand *o, BlasList const *f, BlasList const *k) {
  o->copied = 0;
  for (o->k_outer = 0; o->n_conds == 0 && o->k_outer < 2; o->k_outer++) {
    if (blas_linear_is_matrix(&o->addr, o->k_outer ? k : f, o->k_outer ? f : k, &o->ld)) return 0;
  }
  o->copied = 1;
  int runs_f = blas_list_last_step(f, &o->addr) == 1, runs_k = blas_list_last_step(k, &o->addr) == 1;
  o->k_outer = runs_f != runs_k ? runs_f : f->ext[f->n - 1] >= k->ext[k->n - 1];
  BlasList const *inner = o->k_outer ? f : k;
  o->copy = o->k_outer ? *k : *f;
  for (u32 i = 0; i < inner->n; i++) blas_list_push(&o->copy, inner->id[i], inner->ext[i]);
  o->ld = (u32)blas_list_size(inner);
  return 1;
}

// The product's axes: read by A alone, by B alone, and summed.
typedef struct {
  BlasList a, b, k;
} BlasSides;

// Places the operands, the summed axes in the order that takes fewer copies, and gives
// the copies, one of them the matrix's when it is not the output's.
static u32 blas_product_place(BlasSliceShape *s, BlasSides *x) {
  u32 n[2], ldc;
  u32 kept = s->whole
             && (blas_linear_is_matrix(&s->out, &x->a, &x->b, &ldc) || blas_linear_is_matrix(&s->out, &x->b, &x->a, &ldc));
  for (u32 pass = 0;; pass++) {
    u32 by_a = pass == 1 || (pass == 2 && n[1] <= n[0]);
    blas_list_sort(&x->k, by_a ? &s->a.addr : &s->b.addr);
    u32 copies = blas_operand_place(&s->a, &x->a, &x->k) + blas_operand_place(&s->b, &x->b, &x->k);
    if (copies == 0 || pass == 2) return copies + !kept;
    n[pass] = copies;
  }
}

static int blas_slices_add_slice(KernelEntry const *ke, Term store, BlasSliceShape *s, u32 id, u32 ext, u32 block) {
  u64 str[ke->n_inputs + 1];
  if (s->n_axes == BLAS_SLICE_AXES || !blas_slices_strides(ke, store, id, str)) return 0;
  s->block[s->n_axes]  = block;
  s->axis[s->n_axes++] = uop_range(id, KAX_LOOP, ext);
  return 1;
}

// The most steps of an axis of `ext`, a divisor of it, that are at most `most`; 1 at least.
static u32 blas_slices_block(u32 ext, u64 most) {
  u32 block = most < ext ? (u32)most : ext;
  while (block > 1 && ext % block != 0) block--;
  return block > 1 ? block : 1;
}

// Makes the first axis of x->a, of x->b or of the sum one of the slices' when that saves
// a copy.
static int blas_product_slice(KernelEntry const *ke, Term store, BlasSliceShape *s, BlasSides *x, u32 which) {
  BlasSliceShape was  = *s;
  BlasSides      all  = *x;
  BlasList      *l    = which == 0 ? &x->k : which == 1 ? &x->a : &x->b;
  u32            had  = blas_product_place(s, x), id = l->id[0], ext = l->ext[0];
  int            ok   = l->n > 1 && blas_list_size(l) / ext >= BLAS_SLICE_MIN;
  if (which == 0) {
    for (u32 i = 0; i < s->a.n_conds; i++) ok &= blas_linear_step(&s->a.cond[i], id) == 0;
    for (u32 i = 0; i < s->b.n_conds; i++) ok &= blas_linear_step(&s->b.cond[i], id) == 0;
    ok = ok && s->sums.n < BLAS_SLICE_AXES;
    if (ok) blas_list_push(&s->sums, id, ext);
  } else {
    ok = ok && blas_slices_add_slice(ke, store, s, id, ext, 1);
  }
  if (ok) {
    blas_list_drop_first(l);
    if (blas_product_place(s, x) < had) return 1;
  }
  *s = was;
  *x = all;
  return 0;
}

// Cuts the copy of an operand, f by k elements, to about BLAS_SLICE_COPY of them by
// slicing the output along f's first axes.
static void blas_product_cut(KernelEntry const *ke, Term store, BlasSliceShape *s, BlasList *f, u64 k) {
  for (u64 n; f->n != 0 && (n = blas_list_size(f)) * k > BLAS_SLICE_COPY;) {
    u32 ext = f->ext[0], block = blas_slices_block(ext, BLAS_SLICE_COPY / (n / ext * k));
    while (block < ext && (ext % block != 0 || n / ext * block < BLAS_SLICE_SIDE)) block++;
    if (block == ext || !blas_slices_add_slice(ke, store, s, f->id[0], ext, block)) return;
    f->ext[0] = block;
    if (block != 1) return;
    blas_list_drop_first(f);
  }
}

// The first form: `red` is the kernel's one reduce.
static int blas_product_shape(KernelEntry const *ke, Term store, BlasSliceShape *s) {
  Term      mul = uop_reduce_src(s->red);
  BlasSides x   = {0};
  if (!blas_operand_linear(heap_read(term_val(mul) + 0), ke, &s->dtype, &s->a)
      || !blas_operand_linear(heap_read(term_val(mul) + 1), ke, &s->dtype, &s->b)
      || !blas_linear_of(&s->out, heap_read(term_val(store) + 1))) {
    return 0;
  }
  u32 ids[MAX_AXES], types[MAX_AXES], exts[MAX_AXES], n_k = 0;
  u32 n    = uop_dag_collect_axes(store, ids, types, exts, MAX_AXES);
  int half = blas_is_half(s->dtype);
  s->whole = heap_read(term_val(store) + 2) == s->red && s->out.base >= 0
             && ke->output_dtype == blas_product_dtype(s->dtype);
  for (u32 i = 0; i < n; i++) {
    int in_a = blas_operand_reads(&s->a, ids[i]), in_b = blas_operand_reads(&s->b, ids[i]);
    if (kvar_extent_is_var(exts[i]) || (types[i] != KAX_LOOP && types[i] != KAX_REDUCE)) return 0;
    if (exts[i] == 1) continue;
    if (types[i] == KAX_REDUCE) {
      if (!in_a || !in_b) return 0;
      blas_list_push(&x.k, ids[i], exts[i]);
    } else if (in_a && in_b) {
      // The output's last axis: elements beside each other come from products apart.
      u32 block = blas_linear_step(&s->out, ids[i]) == 1 ? blas_slices_block(exts[i], BLAS_SLICE_EACH) : 1;
      if (!blas_slices_add_slice(ke, store, s, ids[i], exts[i], block)) return 0;
      if (block != 1) {
        s->each      = block;
        s->each_axis = s->n_axes - 1;
      }
    } else if (in_a || in_b) {
      blas_list_push(in_a ? &x.a : &x.b, ids[i], exts[i]);
    } else {
      s->whole = 0;                    // the rest repeats the product along it
    }
  }
  for (u32 i = 0; i < uop_reduce_n_axes(s->red); i++) n_k += uop_range_extent(uop_reduce_range(s->red, i)) != 1;
  if (n_k != x.k.n || x.a.n == 0 || x.b.n == 0 || x.k.n == 0) return 0;   // a matrix by a vector is the loops'
  blas_list_sort(&x.a, &s->out);
  blas_list_sort(&x.b, &s->out);
  for (u32 which = 0; which < 3;) which = blas_product_slice(ke, store, s, &x, which) ? 0 : which + 1;
  blas_product_place(s, &x);
  if (s->a.copied || half) blas_product_cut(ke, store, s, &x.a, blas_list_size(&x.k));
  if (s->b.copied || half) blas_product_cut(ke, store, s, &x.b, blas_list_size(&x.k));
  blas_product_place(s, &x);

  // The output's rows are the matrix's.
  if (blas_list_last_step(&x.a, &s->out) < blas_list_last_step(&x.b, &s->out)) {
    BlasOperand o = s->a; s->a = s->b; s->b = o;
    BlasList    l = x.a;  x.a  = x.b;  x.b  = l;
  }
  u64 M = blas_list_size(&x.a), N = blas_list_size(&x.b), K = blas_list_size(&x.k);
  if (((s->a.copied || half) && M * K > BLAS_SLICE_NUMEL)
      || ((s->b.copied || half) && K * N > BLAS_SLICE_NUMEL)
      || M > INT32_MAX || N > INT32_MAX || K > INT32_MAX) {
    return 0;
  }
  s->M = (u32)M;
  s->N = (u32)N;
  s->K = (u32)K;
  if (!s->whole || !blas_linear_is_matrix(&s->out, &x.a, &x.b, &s->ldc)) s->ldc = 0;
  if (s->ldc != 0 && !s->a.copied && !s->b.copied && !half) {
    return (double)M * N * K >= BLAS_SLICE_MIN * BLAS_SLICE_MIN * BLAS_SLICE_MIN;
  }
  if (M < BLAS_SLICE_MIN || N < BLAS_SLICE_MIN || K < BLAS_SLICE_MIN) return 0;
  if (s->ldc != 0) return 1;
  s->at = uop_const(DT_INT32, 0);
  if (s->each != 1) {
    Term e = uop_range(uop_range_axis_id(s->axis[s->each_axis]), KAX_LOOP, s->each);
    s->at  = uop_int_binary(UOP_IMUL, e, uop_index_const(M * N));
  }
  s->at = blas_list_index(blas_list_index(s->at, &x.a, N), &x.b, 1);
  return 1;
}

static int blas_slices_shape(KernelEntry const *ke, BlasSliceShape *s) {
  Term store = ke->cached_lift.store_root;
  memset(s, 0, sizeof *s);
  s->each = 1;
  if (store == 0 || term_tag(store) != TAG_UOP || term_ext(store) != UOP_STORE || ke->n_inputs == 0) return 0;
  Term value = heap_read(term_val(store) + 2);
  if (term_tag(value) != TAG_UOP || (s->red = blas_slices_find(value)) == 0) return 0;
  if (!(rmu_only_reduce(value) == s->red ? blas_product_shape(ke, store, s) : blas_nested_shape(ke, store, s))) {
    return 0;
  }
  return s->ldc != 0
         || ((u64)s->M * s->N * s->each <= BLAS_SLICE_NUMEL && !cpu_jit_walker_only() && cpu_jit_eligible(ke));
}

// The kernel for the first slice, with the product sum read from one more input.
static Term blas_slices_rest(KernelEntry const *ke, BlasSliceShape const *s) {
  Term store = ke->cached_lift.store_root;
  u32  numel = s->M * s->N * s->each;
  Term buf   = uop_buffer_inst(UOP_SCOPE_GLOBAL, blas_product_dtype(s->dtype), 1, &numel, ke->n_inputs + 1);
  u32  red   = rmu_dtype_of(s->red);
  Term from[BLAS_SLICE_AXES + 1], to[BLAS_SLICE_AXES + 1];
  for (u32 i = 0; i < s->n_axes; i++) {
    from[i] = s->axis[i];
    to[i]   = s->block[i] == 1 ? uop_const(DT_INT32, 0)
                               : uop_range(uop_range_axis_id(s->axis[i]), KAX_LOOP, s->block[i]);
  }
  from[s->n_axes] = s->red;
  to[s->n_axes]   = uop_index_e(buf, s->at);
  if (blas_is_half(red)) to[s->n_axes] = uop_cast(to[s->n_axes], red);   // as the REDUCE rounds
  if (s->valid != 0) {
    to[s->n_axes] = uop_iwhere(uop_substitute(s->valid, from, to, s->n_axes), to[s->n_axes], uop_invalid());
  }
  // Its loops are merged as a kernel's are at materialize: clang took 205 ms over 24 rows
  // of 24, 42 ms over one row of 576.
  return uop_dag_renumber_axes(uop_simplify_ranges(
      uop_store(heap_read(term_val(store) + 0),
                uop_substitute(heap_read(term_val(store) + 1), from, to, s->n_axes + 1),
                uop_substitute(heap_read(term_val(store) + 2), from, to, s->n_axes + 1))));
}

fn void cpu_blas_slices_free(struct CpuBlasSlices *s) {
  if (s != NULL) {
    free(s->stride);
    free(s->a.row);
    free(s->b.row);
  }
  free(s);
}

// The C source of what is left of ke, or NULL when BLAS computes it all.
static char *cpu_blas_slices_src(KernelEntry const *ke) {
  BlasSliceShape s;
  return blas_slices_shape(ke, &s) && s.ldc == 0 ? cpu_jit_render_root(blas_slices_rest(ke, &s)) : NULL;
}

// The runs a copied operand is made of; 0 when they do not fit.
static int blas_matrix_rows(BlasOperand const *o, BlasMatrix *m) {
  BlasList const *l     = &o->copy;
  u32             last  = l->n - 1, at[MAX_AXES] = {0};
  u64             n     = blas_list_size(l) / l->ext[last];
  m->len    = l->ext[last];
  m->step   = blas_linear_step(&o->addr, l->id[last]);
  m->row    = n <= UINT32_MAX ? (BlasRow *)malloc((size_t)n * sizeof(BlasRow)) : NULL;
  m->n_rows = (u32)n;
  if (m->row == NULL) return 0;
  for (u32 r = 0; r < m->n_rows; r++) {
    i64 from = o->addr.base, lo = 0, hi = m->len;
    for (u32 i = 0; i < last; i++) from += blas_linear_step(&o->addr, l->id[i]) * at[i];
    for (u32 c = 0; c < o->n_conds; c++) {
      i64 v = o->cond[c].base, s = blas_linear_step(&o->cond[c], l->id[last]);
      for (u32 i = 0; i < last; i++) v += blas_linear_step(&o->cond[c], l->id[i]) * at[i];
      // Element i is read where v + s * i > 0.
      if (s == 0) {
        if (v <= 0) hi = 0;
      } else if (s > 0) {
        if (v <= 0 && lo < -v / s + 1) lo = -v / s + 1;
      } else {
        i64 end = v > 0 ? (v - 1) / -s + 1 : 0;
        if (hi > end) hi = end;
      }
    }
    if (hi <= lo) lo = hi = 0;
    m->row[r] = (BlasRow){ from + m->step * lo, (u32)lo, (u32)hi };
    for (u32 i = last; i-- > 0;) {
      if (++at[i] < l->ext[i]) break;
      at[i] = 0;
    }
  }
  return 1;
}

static int blas_matrix_of(BlasSliceShape const *s, BlasOperand const *o, BlasMatrix *m) {
  m->input   = o->input;
  m->k_outer = o->k_outer;
  m->ld      = o->ld;
  for (u32 i = 0; i < s->sums.n; i++) m->sum_step[i] = blas_linear_step(&o->addr, s->sums.id[i]);
  if (o->copied) return blas_matrix_rows(o, m);
  m->offset = o->addr.base;
  return 1;
}

// n 16-bit floats, `step` apart, as floats.
static inline void blas_halves_by(u32 dt, u16 const *src, i64 step, u32 n, float *dst) {
  if (dt == DT_BF16) {
    for (u32 i = 0; i < n; i++) dst[i] = bf16_to_f32(src[(i64)i * step]);
  } else {
    for (u32 i = 0; i < n; i++) dst[i] = fp16_to_f32_manual(src[(i64)i * step]);
  }
}

static void blas_halves(u32 dt, void const *src, i64 step, u32 n, float *dst) {
  if (step == 1) {
    blas_halves_by(dt, (u16 const *)src, 1, n, dst);   // the loop a compiler vectorizes
  } else {
    blas_halves_by(dt, (u16 const *)src, step, n, dst);
  }
}

static void blas_matrix_copy(BlasMatrix const *m, u32 dt, char const *src, char *dst) {
  u32 from_size = dtype_itemsize(dt), size = dtype_itemsize(blas_product_dtype(dt));
  for (u32 r = 0; r < m->n_rows; r++, dst += (size_t)m->len * size) {
    BlasRow     w    = m->row[r];
    char const *from = src + w.from * from_size;
    if (w.lo != 0) memset(dst, 0, (size_t)w.lo * size);
    if (from_size != size) {
      blas_halves(dt, from, m->step, w.hi - w.lo, (float *)dst + w.lo);
    } else if (m->step == 1) {
      memcpy(dst + (size_t)w.lo * size, from, (size_t)(w.hi - w.lo) * size);
    } else if (size == sizeof(float)) {
      for (u32 i = w.lo; i < w.hi; i++) ((float *)dst)[i] = ((float const *)from)[(i64)(i - w.lo) * m->step];
    } else {
      for (u32 i = w.lo; i < w.hi; i++) ((double *)dst)[i] = ((double const *)from)[(i64)(i - w.lo) * m->step];
    }
    if (w.hi != m->len) memset(dst + (size_t)w.hi * size, 0, (size_t)(m->len - w.hi) * size);
  }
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
  f->dtype  = s.dtype;
  f->M      = s.M;
  f->N      = s.N;
  f->K      = s.K;
  f->ldc    = s.ldc;
  f->out    = s.out.base;
  f->n_axes = s.n_axes;
  f->n_sums = s.sums.n;
  f->each   = s.each;
  f->stride = (u64 *)calloc((size_t)(s.n_axes + 1) * (ke->n_inputs + 1), sizeof(u64));
  if (f->stride == NULL || !blas_matrix_of(&s, &s.a, &f->a) || !blas_matrix_of(&s, &s.b, &f->b)) return f;
  for (u32 i = 0; i < s.sums.n; i++) f->sum_extent[i] = s.sums.ext[i];
  for (u32 i = 0; i < s.n_axes; i++) {
    u64 *stride = f->stride + (size_t)i * (ke->n_inputs + 1);
    f->extent[i] = uop_range_extent(s.axis[i]) / s.block[i];
    (void)blas_slices_strides(ke, ke->cached_lift.store_root, uop_range_axis_id(s.axis[i]), stride);
    if (s.each != 1 && i == s.each_axis) {
      f->each_step[0] = (i64)stride[s.a.input];
      f->each_step[1] = (i64)stride[s.b.input];
    }
    for (u32 j = 0; j <= ke->n_inputs; j++) stride[j] *= s.block[i];
  }
  f->takes = s.ldc != 0;
  if (f->takes) return f;
  char *src = cpu_jit_render_root(blas_slices_rest(ke, &s));
  if (src == NULL) return f;
  u64         key  = cpu_src_hash(src);
  CpuJitSlot *slot = cpu_jit_find_slot(key);
  f->rest  = slot != NULL && slot->func != NULL ? slot->func : cpu_jit_build(ke, key, src);
  f->takes = f->rest != NULL;
  free(src);
  return f;
}

static int blas_slices_takes(KernelEntry const *ke) {
  BlasSliceShape s;
  return blas_slices_shape(ke, &s);
}

// 1 iff the last slice's matrix, whose rows and columns count `side` and K, ends
// inside its buffer: BLAS reads all of it, where the data gradient's kernel need not.
static int blas_slices_inside(KernelEntry const *ke, struct CpuBlasSlices const *f, BlasMatrix const *m, u32 side,
                              i64 each_step, u32 const *bufs) {
  if (m->row != NULL) return 1;
  i64 end = m->offset + (i64)((m->k_outer ? f->K : side) - 1) * m->ld + (m->k_outer ? side : f->K)
          + (f->each - 1) * each_step;
  for (u32 i = 0; i < f->n_axes; i++) {
    end += (i64)f->stride[(size_t)i * (ke->n_inputs + 1) + m->input] * (f->extent[i] - 1);
  }
  for (u32 i = 0; i < f->n_sums; i++) end += m->sum_step[i] > 0 ? m->sum_step[i] * (f->sum_extent[i] - 1) : 0;
  return m->offset >= 0 && (u64)end * dtype_itemsize(f->dtype) <= cpu_buf_nbytes(bufs[m->input]);
}

// The next values of the counters step[], the first the fastest; 0 past the last.
static int blas_slices_next(u32 *step, u32 const *extent, u32 n) {
  for (u32 i = 0; i < n; i++) {
    if (++step[i] < extent[i]) return 1;
    step[i] = 0;
  }
  return 0;
}

// The matrix m of the slice at element `at` of its buffer, `side` by K, its rows *ld
// apart: the one there, or a copy in `copy`.
static void const *blas_matrix_at(struct CpuBlasSlices const *f, BlasMatrix const *m, u32 side, u32 buf, i64 at,
                                  char *copy, i64 *held, u32 *ld) {
  u32         size = dtype_itemsize(f->dtype), rows = m->k_outer ? f->K : side, len = m->k_outer ? side : f->K;
  char const *data = (char const *)CPU_BUFS[buf].data + at * size;
  *ld = m->ld;
  if (m->row == NULL && !blas_is_half(f->dtype)) return data + m->offset * size;
  if (m->row == NULL) *ld = len;
  if (*held == at) return copy;
  if (m->row != NULL) blas_matrix_copy(m, f->dtype, data, copy);
  for (u32 r = 0; m->row == NULL && r < rows; r++) {
    blas_halves(f->dtype, data + (m->offset + (i64)r * m->ld) * size, 1, len, (float *)copy + (size_t)r * len);
  }
  *held = at;
  return copy;
}

static int blas_try_slices(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  struct CpuBlasSlices const *f = blas_slices_of(ke);
  if (f == NULL || !f->takes || !blas_slices_inside(ke, f, &f->a, f->M, f->each_step[0], in_buf_ids)
      || !blas_slices_inside(ke, f, &f->b, f->N, f->each_step[1], in_buf_ids)) {
    return 0;
  }
  u32         ni   = ke->n_inputs, dt = blas_product_dtype(f->dtype), size = dtype_itemsize(dt), lda, ldb;
  size_t      n_a  = f->a.row != NULL || blas_is_half(f->dtype) ? (size_t)f->M * f->K : 0;
  size_t      n_b  = f->b.row != NULL || blas_is_half(f->dtype) ? (size_t)f->N * f->K : 0;
  size_t      n_c  = f->ldc == 0 ? (size_t)f->M * f->N * f->each : 0;
  char       *work = (char *)malloc((n_a + n_b + n_c + 1) * size);
  char       *mat  = work + (n_a + n_b) * size;
  void const *ins [ni + 1];
  unsigned    nums[ni + 1];
  unsigned    kvar_vals[KVAR_USED_CAP];
  if (work == NULL) return 0;
  cpu_jit_kvar_vals(ke, kvar_vals);
  for (u32 i = 0; i < ni; i++) nums[i] = ke->input_numels[i];
  nums[ni] = (unsigned)n_c;
  ins [ni] = mat;
  u32 step[BLAS_SLICE_AXES] = {0};
  i64 held_a = -1, held_b = -1;
  do {
    u64 off[ni + 1];
    for (u32 j = 0; j <= ni; j++) {
      off[j] = 0;
      for (u32 a = 0; a < f->n_axes; a++) off[j] += f->stride[(size_t)a * (ni + 1) + j] * step[a];
    }
    for (u32 j = 0; j < ni; j++) {
      ins[j] = (char const *)CPU_BUFS[in_buf_ids[j]].data + off[j] * dtype_itemsize(ke->input_dtypes[j]);
    }
    char *out = (char *)CPU_BUFS[out_buf_id].data + off[ni] * dtype_itemsize(ke->output_dtype);
    for (u32 e = 0; e < f->each; e++) {
      u32   sum[BLAS_SLICE_AXES] = {0};
      char *to   = f->ldc == 0 ? mat + (size_t)e * f->M * f->N * size : out + f->out * size;
      int   more = 0;
      do {
        i64 at_a = (i64)off[f->a.input] + e * f->each_step[0], at_b = (i64)off[f->b.input] + e * f->each_step[1];
        for (u32 i = 0; i < f->n_sums; i++) {
          at_a += f->a.sum_step[i] * sum[i];
          at_b += f->b.sum_step[i] * sum[i];
        }
        void const *a = blas_matrix_at(f, &f->a, f->M, in_buf_ids[f->a.input], at_a, work, &held_a, &lda);
        void const *b = blas_matrix_at(f, &f->b, f->N, in_buf_ids[f->b.input], at_b, work + n_a * size, &held_b, &ldb);
        blas_emit_gemm(dt, f->M, f->N, f->K, lda, ldb, f->ldc == 0 ? f->N : f->ldc, f->a.k_outer, !f->b.k_outer,
                       a, b, more, to);
        more = 1;
      } while (blas_slices_next(sum, f->sum_extent, f->n_sums));
    }
    if (f->ldc == 0) f->rest(out, ins, (unsigned)ke->output_numel, nums, kvar_vals);
  } while (blas_slices_next(step, f->extent, f->n_axes));
  free(work);
  BLAS_GEMM_DISPATCH_DAG++;
  return 1;
}

#else  // !HAVE_BLAS

fn void      cpu_blas_slices_free(struct CpuBlasSlices *s) { free(s); }
static char *cpu_blas_slices_src (KernelEntry const *ke)   { (void)ke; return NULL; }

#endif
