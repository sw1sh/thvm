// softmax(q k^T / sqrt(d) + mask) v (tinygrad mixin/rand.py:315-329 at 3f62a5df), the
// scores summed in at least float32: the mask is additive, or -inf where a bool one is
// false, or, with `causal`, 0 on and below the diagonal and -inf above.  No dropout; a
// symbolic d fails, as tinygrad's math.sqrt of one does.
fn Tensor nn_scaled_dot_product_attention(Tensor q, Tensor k, Tensor v, Tensor mask,
                                          int causal) {
  u32 nk = k.shape.ndim;
  if (nk < 2 || q.shape.ndim == 0 || (causal && mask.t != 0)
      || kvar_extent_is_var(q.shape.dims[q.shape.ndim - 1])) {
    q.t = 0;
    return q;
  }
  u32 perm[MAX_DIM];
  for (u32 i = 0; i < nk; i++) {
    perm[i] = i;
  }
  perm[nk - 2] = nk - 1;
  perm[nk - 1] = nk - 2;
  Tensor qk = nn_dot_in(q, nn_permute(k, nk, perm), nn_promote(nn_promote(q.dtype, k.dtype), DT_FP32));
  if (qk.t == 0) {
    return qk;
  }
  qk = nn_binop_f(UOP_MUL, qk, 1.0 / sqrt((double)q.shape.dims[q.shape.ndim - 1]));
  if (causal) {
    Tensor tri = nn_tri(nn_full(1, qk.dtype, qk.shape), 0, 1);
    Tensor zero = nn_full(0, qk.dtype, qk.shape);
    mask = nn_where(tri, zero, nn_full(-INFINITY, qk.dtype, qk.shape));
    if (mask.t == 0) {
      return mask;
    }
  }
  if (mask.t != 0) {
    if (mask.dtype == DT_BOOL) {
      mask = nn_where(mask, nn_full(0, qk.dtype, mask.shape), nn_full(-INFINITY, qk.dtype, mask.shape));
    }
    qk = nn_binop(UOP_ADD, qk, mask);
  }
  return nn_dot(nn_softmax(nn_cast(qk, q.dtype), -1, 0), v);
}
