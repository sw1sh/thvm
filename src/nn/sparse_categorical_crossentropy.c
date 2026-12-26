// The mean negative log-likelihood of log_softmax(x) over `axis` at the int labels
// y, in x's dtype, over the labels that are not -1 (tinygrad mixin/op.py:1759-1785 at
// 3f62a5df, without smoothing).  The one-hot is an in-graph compare against an arange
// (:1030-1033), so a TinyJit replay reads each step's labels; a select by it, where
// tinygrad multiplies, keeps the other classes' -inf out of the sum.
fn Tensor nn_sparse_categorical_crossentropy(Tensor x, Tensor y, i32 axis) {
  u32 nd = x.shape.ndim;
  u32 ax = (u32)(axis < 0 ? axis + (i32)nd : axis);
  u32 n = x.shape.dims[ax];
  if (y.shape.ndim + 1 != nd || nd > MAX_DIM) {
    x.t = 0;
    return x;
  }
  // y.unsqueeze(ax) == arange(n).reshape(n, 1, ...).
  u32 ys[MAX_DIM], as[MAX_DIM], all[MAX_DIM];
  for (u32 i = 0, j = 0; i < nd; i++) {
    ys[i] = i == ax ? 1 : y.shape.dims[j++];
  }
  Tensor yu = nn_reshape(y, nd, ys);
  as[0] = n;
  for (u32 i = 1; i < nd - ax; i++) {
    as[i] = 1;
  }
  Tensor ar = nn_reshape(nn_arange(0, n, 1, DT_INT32), nd - ax, as);
  Tensor lp = nn_softmax(x, (i32)ax, 1);
  Tensor l  = nn_where(nn_binop(UOP_CMPEQ, yu, ar), lp, nn_scalar(lp, 0.0, 0));
  l = nn_reduce(REDUCE_SUM, nn_cast(l, nn_sum_dtype(l.dtype)), 1, &ax, 0);
  for (u32 i = 0; i < l.shape.ndim; i++) {
    all[i] = i;
  }
  // No unsigned label is -1.
  if (!dtype_is_signed(y.dtype)) {
    return nn_cast(nn_binop_f(UOP_MUL, nn_mean(l, l.shape.ndim, all, 0), -1.0), lp.dtype);
  }
  Tensor ignored = nn_binop(UOP_CMPEQ, y, nn_scalar(y, -1.0, 0));
  Tensor kept    = nn_where(ignored, nn_full(0.0, l.dtype, y.shape), nn_full(1.0, l.dtype, y.shape));
  Tensor count   = nn_reduce(REDUCE_SUM, kept, y.shape.ndim, all, 0);
  Tensor total   = nn_unary(UOP_NEG, nn_reduce(REDUCE_SUM, l, l.shape.ndim, all, 0));
  return nn_cast(nn_binop(UOP_MUL, total, nn_unary(UOP_RECIP, count)), lp.dtype);
}
