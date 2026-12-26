// Tensor.cast: x itself at its own dtype.
fn Tensor nn_cast(Tensor x, u32 dtype) {
  if (x.t == 0 || x.dtype == dtype) {
    return x;
  }
  x.t     = uop_cast(x.t, dtype);
  x.dtype = dtype;
  return x;
}
