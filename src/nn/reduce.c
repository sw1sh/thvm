// Tensor._reduce: a REDUCE_* over the n axes (distinct, in range), which drops
// them from the shape, or with keepdim reshapes them back as 1s.
fn Tensor nn_reduce(u32 kind, Tensor x, u32 n, u32 const *axes, int keepdim) {
  u8 drop[MAX_DIM] = {0};
  for (u32 i = 0; i < n; i++) {
    drop[axes[i]] = 1;
  }
  Tensor r = x;
  r.shape.ndim = 0;
  for (u32 i = 0; i < x.shape.ndim; i++) {
    if (!drop[i]) {
      r.shape.dims[r.shape.ndim++] = x.shape.dims[i];
    }
  }
  r.t = x.t == 0 ? 0 : uop_reduce_axes(kind, n, axes, x.t);
  if (!keepdim) {
    return r;
  }
  u32 kept[MAX_DIM];
  for (u32 i = 0; i < x.shape.ndim; i++) {
    kept[i] = drop[i] ? 1 : x.shape.dims[i];
  }
  return nn_reshape(r, x.shape.ndim, kept);
}

// The dtype a sum of d accumulates in (tinygrad's sum_acc_dtype, dtype.py:219-223 at
// 3f62a5df): at least float32, or at least 32 bits of an integer's own sign.
static u32 nn_sum_dtype(u32 d) {
  int is_signed = d == DT_BOOL || dtype_is_signed(d);
  return nn_promote(d, dtype_is_float(d) ? DT_FP32 : is_signed ? DT_INT32 : DT_UINT32);
}

// Tensor.mean (mixin/op.py:540-543 at 3f62a5df): the sum, in the dtype sums accumulate
// in, times 1 / (the reduced count), and only the result in x's dtype, or float32 for an
// int; nan over an empty axis, tinygrad's 0 / 0.
fn Tensor nn_mean(Tensor x, u32 n, u32 const *axes, int keepdim) {
  u64 count = 1;
  for (u32 i = 0; i < n; i++) {
    count *= x.shape.dims[axes[i]];
  }
  u32 out = dtype_is_float(x.dtype) ? x.dtype : DT_FP32;
  Tensor s = nn_reduce(REDUCE_SUM, nn_cast(x, nn_sum_dtype(x.dtype)), n, axes, keepdim);
  return nn_cast(nn_binop_f(UOP_MUL, s, count != 0 ? 1.0 / (double)count : NAN), out);
}
