// tinygrad's Tensor.scatter_reduce and scatter (mixin/op.py:1102-1202 at 3f62a5df).

// -x, or -1 - x for an int, under which the least value stays one: a min is the max of these.
static Tensor nn_opposite(Tensor x) {
  if (dtype_is_float(x.dtype)) {
    return nn_unary(UOP_NEG, x);
  }
  return x.dtype == DT_BOOL ? nn_binop(UOP_CMPEQ, x, nn_scalar(x, 0, 0))
                            : nn_sub(nn_scalar(x, -1, 0), x);
}

// What `kind` folds from: 0, 1, or the dtype's end that every value beats.
static Tensor nn_scatter_identity(Tensor x, u32 kind) {
  Tensor r = nn_scalar(x, 0, 0);
  u32 bits;
  r.t = scatter_identity_bits(kind, x.dtype, &bits)
      ? uop_const(x.dtype, bits)
      : uop_const64(x.dtype, kind == SCATTER_MAX ? 1ull << 63 : UINT64_MAX >> dtype_is_signed(x.dtype));
  return r;
}

// v of idx's shape, or of its own last axis of 1, as (x's shape, index positions): the last axis
// spread to `last`, exchanged with dim, zeros up to x.
static Tensor nn_scatter_align(Tensor v, Tensor x, u32 dim, u32 last) {
  u32 nd = x.shape.ndim, wide[MAX_DIM], swap[MAX_DIM], pad[2 * MAX_DIM] = {0};
  int padded = 0;
  for (u32 i = 0; i <= nd; i++) {
    wide[i] = i < nd ? v.shape.dims[i] : last;
    swap[i] = i == dim ? nd : i == nd ? dim : i;
  }
  v = nn_permute(nn_expand(v, nd + 1, wide), nd + 1, swap);
  for (u32 i = 0; i < nd; i++) {
    if (v.shape.dims[i] != x.shape.dims[i]) {
      pad[2 * i + 1] = x.shape.dims[i] - v.shape.dims[i];
      padded = 1;
    }
  }
  return padded ? nn_move(UOP_PAD, v, nd + 1, pad) : v;
}

// The folds over a one-hot mask of idx, with no data-dependent store.  tinygrad's replace
// chains one select for each position of the index (_masked_merge, :1195-1202); here the last
// write is the largest position that lands, so the graph has one size.
static Tensor nn_scatter_one_hot(Tensor x, Tensor idx, Tensor src, u32 dim, u32 kind,
                                 int include_self) {
  u32 nd = x.shape.ndim, n = x.shape.dims[dim], hits = idx.shape.dims[dim];
  if (nd >= MAX_DIM) {
    x.t = 0;
    return x;
  }
  if (kind == SCATTER_MIN) {
    return nn_opposite(nn_scatter_one_hot(nn_opposite(x), idx, nn_opposite(src), dim, SCATTER_MAX,
                                          include_self));
  }
  u32 one[MAX_DIM];
  memcpy(one, idx.shape.dims, sizeof one);
  one[nd] = 1;
  Tensor mask = nn_binop(UOP_CMPEQ, nn_reshape(idx, nd + 1, one), nn_arange(0, n, 1, DT_INT32));
  mask = nn_scatter_align(mask, x, dim, n);
  src  = nn_scatter_align(nn_reshape(src, nd + 1, one), x, dim, n);
  if (kind == SCATTER_REPLACE) {
    Tensor at   = nn_arange(0, hits, 1, DT_INT32);
    Tensor last = nn_reduce(REDUCE_MAX, nn_where(mask, at, nn_scalar(at, -1, 0)), 1, &nd, 1);
    Tensor hit  = nn_where(nn_binop(UOP_CMPEQ, last, at), src, nn_scalar(src, 0, 0));
    hit  = nn_reduce(x.dtype == DT_BOOL ? REDUCE_MAX : REDUCE_SUM, hit, 1, &nd, 0);
    last = nn_reshape(last, nd, x.shape.dims);
    return nn_where(nn_cmplt(last, nn_scalar(last, 0, 0)), x, hit);
  }
  Tensor identity = nn_scatter_identity(x, kind);
  u32    fold     = kind == SCATTER_SUM ? REDUCE_SUM : kind == SCATTER_PROD ? REDUCE_PROD : REDUCE_MAX;
  Tensor s        = nn_reduce(fold, nn_where(mask, src, identity), 1, &nd, 0);
  Tensor self     = include_self ? x : nn_where(nn_reduce(REDUCE_MAX, mask, 1, &nd, 0), identity, x);
  return kind == SCATTER_MAX ? nn_maximum(s, self)
                             : nn_binop(kind == SCATTER_SUM ? UOP_ADD : UOP_MUL, s, self);
}

// One UOP_SCATTER on the CPU, where it takes the operands (uop/scatter.c).
static Tensor nn_scatter_fold(Tensor x, Tensor idx, Tensor src, u32 dim, u32 kind,
                              int include_self) {
  if (CURRENT_BACKEND == &CPU_BACKEND && x.t != 0 && src.t != 0) {
    Term t = uop_scatter(x.t, idx.t, src.t, dim, kind, (u32)include_self);
    if (t != 0) {
      x.t = t;
      return x;
    }
  }
  return nn_scatter_one_hot(x, idx, src, dim, kind, include_self);
}

// src, cut to idx's shape, folded into x at the int idx along `dim` by a SCATTER_* kind, or
// NN_SCATTER_MEAN: a position outside the axis is dropped, a repeated one folds every value,
// and REPLACE keeps the last.  Without include_self a written element leaves x's own value
// out.  Sums run in nn_sum_dtype: a half keeps its dtype, an int's sum has at least 32 bits,
// and its mean is float32.
fn Tensor nn_scatter(Tensor x, Tensor idx, Tensor src, u32 dim, u32 kind, int include_self) {
  u32 nd = x.shape.ndim, cut = 0;
  int ok = x.t != 0 && idx.t != 0 && src.t != 0 && idx.shape.ndim == nd && src.shape.ndim == nd
        && dim < nd && kind <= NN_SCATTER_MEAN && x.dtype == src.dtype && !dtype_is_packed(x.dtype)
        && dtype_is_int(idx.dtype) && !dtype_is_packed(idx.dtype);
  for (u32 i = 0; ok && i < nd; i++) {
    ok = (i == dim || nn_extent_within(idx.shape.dims[i], x.shape.dims[i]))
      && nn_extent_within(idx.shape.dims[i], src.shape.dims[i]);
    cut |= idx.shape.dims[i] != src.shape.dims[i];
  }
  if (!ok) {
    x.t = 0;
    return x;
  }
  if (cut) {
    src = nn_shrink_to(src, idx.shape.dims);
  }
  if (kind != SCATTER_SUM && kind != NN_SCATTER_MEAN) {
    return nn_scatter_fold(x, idx, src, dim, kind, include_self);
  }
  int is_float = dtype_is_float(x.dtype);
  u32 acc      = nn_sum_dtype(x.dtype);
  Tensor sum   = nn_scatter_fold(nn_cast(x, acc), idx, nn_cast(src, acc), dim, SCATTER_SUM, include_self);
  if (kind == SCATTER_SUM) {
    return nn_cast(sum, is_float ? x.dtype : acc);
  }
  // tinygrad's count of the hits, and of x where it takes part: ones added to ones.
  Tensor count = nn_scatter_fold(nn_full(1, DT_FP32, x.shape), idx, nn_full(1, DT_FP32, idx.shape), dim,
                                 SCATTER_SUM, include_self);
  u32 wide = nn_promote(acc, DT_FP32);
  sum = nn_binop(UOP_MUL, nn_cast(sum, wide), nn_unary(UOP_RECIP, nn_cast(count, wide)));
  return nn_cast(sum, is_float ? x.dtype : DT_FP32);
}
