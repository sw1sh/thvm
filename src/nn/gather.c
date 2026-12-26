// tinygrad's Tensor.gather (mixin/op.py:1048-1066 at 3f62a5df): x beside a one-hot mask
// of idx over a new last axis, summed along it.  Codegen folds the sum to one load
// (uop/reduce_collapse.c); its gradient reads the whole axis for each index.
static Tensor nn_gather_one_hot(Tensor x, Tensor idx, u32 dim) {
  u32 nd = x.shape.ndim, n = x.shape.dims[dim];
  u32 cut[MAX_DIM], xs[MAX_DIM], is[MAX_DIM], swap[MAX_DIM];
  if (nd >= MAX_DIM) {
    x.t = 0;
    return x;
  }
  int smaller = 0;
  for (u32 i = 0; i < nd; i++) {
    cut[i]  = i == dim ? n : idx.shape.dims[i];
    xs[i]   = cut[i];
    is[i]   = idx.shape.dims[i];
    swap[i] = i;
    smaller |= cut[i] != x.shape.dims[i];
  }
  xs[nd] = is[nd] = 1;
  swap[dim] = nd;
  swap[nd]  = dim;
  Tensor v = smaller ? nn_shrink_to(x, cut) : x;
  v = nn_permute(nn_reshape(v, nd + 1, xs), nd + 1, swap);
  Tensor mask = nn_binop(UOP_CMPEQ, nn_reshape(idx, nd + 1, is), nn_arange(0, n, 1, DT_INT32));
  return nn_reduce(REDUCE_SUM, nn_where(mask, v, nn_scalar(v, 0.0, 0)), 1, &nd, 0);
}

// 1 iff an extent lies within `of` at every value of a symbolic one.
static int nn_extent_within(u32 extent, u32 of) {
  return extent == of || (extent <= of && !kvar_extent_is_var(of));
}

// x read along `dim` at the int idx, 0 where an index is outside the axis: idx's shape,
// which off `dim` is at most x's.  On the CPU it is one UOP_GATHER, whose gradient is a
// scatter; the GPU backends compile neither (docs/NN/gather_scatter.md), and a symbolic
// extent has no UOP_GATHER, so there it is the one-hot sum.
fn Tensor nn_gather(Tensor x, Tensor idx, u32 dim) {
  u32 nd = x.shape.ndim;
  int ok = x.t != 0 && idx.t != 0 && idx.shape.ndim == nd && dim < nd
        && dtype_is_int(idx.dtype) && !dtype_is_packed(idx.dtype);
  for (u32 i = 0; ok && i < nd; i++) {
    ok = i == dim || nn_extent_within(idx.shape.dims[i], x.shape.dims[i]);
  }
  if (!ok) {
    x.t = 0;
    return x;
  }
  if (CURRENT_BACKEND == &CPU_BACKEND) {
    Term t = uop_gather(x.t, idx.t, dim);
    if (t != 0) {
      x.t     = t;
      x.shape = idx.shape;
      return x;
    }
  }
  return nn_gather_one_hot(x, idx, dim);
}
