// Tensor._binop: broadcast a and b, compute a mixed pair in their least upper
// dtype (nn_promote, tinygrad mixin/elementwise.py:24-34), then the binary op.
fn Tensor nn_binop(u32 op, Tensor a, Tensor b) {
  if (a.t == 0 || b.t == 0 || !nn_broadcast(&a, &b)) {
    a.t = 0;
    return a;
  }
  if (a.dtype != b.dtype) {
    u32 d = nn_promote(a.dtype, b.dtype);
    a = nn_cast(a, d);
    b = nn_cast(b, d);
  }
  a.t = uop_binary(op, a.t, b.t);
  return a;
}

// a - b as Tensor.sub builds it (mixin/elementwise.py:116-118 at 3f62a5df): a + (-b) after
// the promotion, so an unsigned or bool b is negated as a number of the result's dtype.
fn Tensor nn_sub(Tensor a, Tensor b) {
  if (a.dtype != b.dtype) {
    u32 d = nn_promote(a.dtype, b.dtype);
    a = nn_cast(a, d);
    b = nn_cast(b, d);
  }
  return nn_binop(UOP_ADD, a, nn_unary(UOP_NEG, b));
}
