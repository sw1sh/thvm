// A unary UOp (NEG, RECIP, EXP2, LOG2, SQRT, ...) at x's shape and dtype; every one but
// NEG takes an int or bool in float32 (tinygrad's least_upper_float).
fn Tensor nn_unary(u32 op, Tensor x) {
  if (op != UOP_NEG && !dtype_is_float(x.dtype)) {
    x = nn_cast(x, DT_FP32);
  }
  x.t = x.t == 0 ? 0 : uop_unary(op, x.t);
  return x;
}
