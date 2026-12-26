// softmax over one axis (tinygrad mixin/op.py:680-731), or with `log` its
// log_softmax: x - max, exp, and the sum's reciprocal or log.  The max is
// detached, as tinygrad's _softmax's: its gradient is 0 but for rounding, which
// left ~1e-7 at the argmax.  Ints subtract in float32, where tinygrad's x - max
// wraps an unsigned or int8 x.  x - max is cast to `dtype`, the result's.
fn Tensor nn_softmax_in(Tensor x, i32 axis, int log, u32 dtype) {
  x = dtype_is_float(x.dtype) ? x : nn_cast(x, nn_promote(DT_FP32, dtype));
  u32 ax = (u32)(axis < 0 ? axis + (i32)x.shape.ndim : axis);
  Tensor m = nn_reduce(REDUCE_MAX, x, 1, &ax, 1);
  m.t = uop_detach(m.t);
  Tensor shifted = nn_cast(nn_sub(x, m), dtype);
  Tensor e = nn_elementwise(NN_EXP, shifted);
  Tensor s = nn_reduce(REDUCE_SUM, e, 1, &ax, 1);
  if (log) {
    return nn_sub(shifted, nn_elementwise(NN_LOG, s));
  }
  return nn_binop(UOP_MUL, e, nn_unary(UOP_RECIP, s));
}

fn Tensor nn_softmax(Tensor x, i32 axis, int log) {
  return nn_softmax_in(x, axis, log, dtype_is_float(x.dtype) ? x.dtype : DT_FP32);
}
