// tinygrad's Ops.CONTIGUOUS_BACKWARD (mixin/elementwise.py:50-54): src
// forward, and the gradient passing it is made contiguous (uop_grad.c).
fn Term uop_contiguous_backward(Term src) {
  u64 loc = heap_alloc(1);
  heap_set(loc, src);
  return term_new(0, TAG_UOP, UOP_CONTIGUOUS_BACKWARD, loc);
}
