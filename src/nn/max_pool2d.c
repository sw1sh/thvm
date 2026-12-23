// max pool over the last nk axes without padding (tinygrad mixin/op.py:1335-1378):
// the _pool unfold, then a max over its window axes.
fn Tensor nn_max_pool2d(Tensor x, u32 nk, u32 const *k, u32 const *s, u32 const *d) {
  u32 nd = x.shape.ndim;
  if (nk == 0 || nk > nd || nd + nk > MAX_DIM) {
    x.t = 0;
    return x;
  }
  Tensor p = nn_pool(x, nk, k, s, d);
  if (p.t == 0) {
    return p;
  }
  u32 axes[MAX_DIM];
  for (u32 j = 0; j < nk; j++) {
    axes[j] = p.shape.ndim - nk + j;
  }
  return nn_reduce(REDUCE_MAX, p, nk, axes, 0);
}
