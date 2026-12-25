// Tensor.arange as tinygrad builds it (mixin/op.py:189-218): the running sum
// of a lazy full of step plus start - step, cast to dtype, a sum codegen folds
// to index math (uop/reduce_collapse.c).  _pool unfolds a window of n by
// repeating its input about n times, an index past int32 once n passes 2^15,
// so a longer ramp takes its counts as q * 2^15 + r from a count of the q
// blocks and a short ramp of ones, times step: the folded value.  The block
// count splits again past 2^15 (past 2^30 elements).
#define NN_RAMP_MAX (1u << 15)

// 1 iff the int v lies outside int32.
static int nn_arange_wide(double v) {
  return v < -2147483648.0 || v > 2147483647.0;
}

// v, 2v, ..., nv in dtype dt: _cumalu's zero pad, pool and sum over a full of v.
static Tensor nn_ramp(u32 n, u32 dt, double v) {
  Shape s = {1, {n}};
  u32 pad[2] = {n - 1, 0};
  u32 one = 1, axis = 1;
  Tensor x = nn_move(UOP_PAD, nn_full(v, dt, s), 1, pad);
  return nn_reduce(REDUCE_SUM, nn_pool(x, 1, &n, &one, &one), 1, &axis, 0);
}

// 1, 2, ..., n in int dtype dt: one ramp, or past NN_RAMP_MAX the counts
// (b - 1) * 2^15 + r over the blocks b of 2^15, b itself a count.
static Tensor nn_count(u32 n, u32 dt) {
  if (n <= NN_RAMP_MAX) {
    return nn_ramp(n, dt, 1);
  }
  u32 q = (n + NN_RAMP_MAX - 1) / NN_RAMP_MAX, flat = q * NN_RAMP_MAX;
  u32 qs[2] = {q, 1}, rs[2] = {1, NN_RAMP_MAX}, keep[2] = {0, n};
  Tensor b  = nn_count(q, dt);
  Tensor hi = nn_binop(UOP_MUL, nn_sub(b, nn_scalar(b, 1, 0)), nn_scalar(b, NN_RAMP_MAX, 0));
  Tensor r  = nn_binop(UOP_ADD, nn_reshape(hi, 2, qs), nn_reshape(nn_ramp(NN_RAMP_MAX, dt, 1), 2, rs));
  return nn_move(UOP_SHRINK, nn_reshape(r, 1, &flat), 1, keep);
}

fn Tensor nn_arange(double start, double stop, double step, u32 dtype) {
  // A symbolic stop (KVAR_BASE | id), as tinygrad's arange of a Variable: the
  // ramp to its upper bound, cut to its current value.
  if (start == 0 && step == 1 && stop >= (double)KVAR_BASE && stop <= (double)UINT32_MAX
      && kvar_extent_static((u32)stop) != 0) {
    u32 cut[2] = {0, (u32)stop};
    return nn_move(UOP_SHRINK, nn_arange(0, kvar_extent_static((u32)stop), 1, dtype), 1, cut);
  }
  // ceil((stop - start) / step) without libm, which libthvm_py does not link.
  double len = step != 0 ? (stop - start) / step : 0;
  Tensor r = {0, dtype, {1, {0}}};
  if (len > (double)(KVAR_BASE - NN_RAMP_MAX)) {
    return r;
  }
  u32 n = len > 0 ? (u32)len : 0;
  n += len > 0 && (double)n < len;
  if (n == 0) {
    r.t = term_new(0, TAG_TEN, dtype, tensor_alloc(CURRENT_BACKEND, r.shape, dtype));
    return r;
  }
  // An int ramp runs in int32, or int64 for a 64-bit one, one past 2^31
  // elements, or one whose start, step or values leave int32.
  int is_float = dtype_is_float(dtype);
  int wide     = n > 2147483647u || dtype == DT_INT64 || dtype == DT_UINT64
              || nn_arange_wide(start - step) || nn_arange_wide(step)
              || nn_arange_wide(start + (double)(n - 1) * step);
  u32 idt = wide ? DT_INT64 : DT_INT32;
  u32 acc = is_float ? nn_promote(dtype, DT_FP32) : idt;
  if (n <= NN_RAMP_MAX) {
    r = nn_ramp(n, acc, step);
  } else {
    r = nn_count(n, idt);
    r = nn_binop(UOP_MUL, nn_cast(r, acc), nn_scalar(nn_cast(r, acc), step, is_float));
  }
  r = nn_binop(UOP_ADD, r, nn_scalar(r, start - step, is_float));
  return nn_cast(r, dtype);
}
