// Heap layout: [src, NUM(dst_dtype)].  Float to float, a CONST folds as
// tinygrad's root.const_like(c.val) (uop/symbolic.py:151-155).

fn Term uop_cast(Term src, u32 dst_dtype) {
  u32 src_dtype = DT_FP32;
  if (term_dtype_in(src, 0, &src_dtype) && src_dtype == dst_dtype) {
    return src;
  }

  // A CAST of a CONST to or from an int dtype stays a node; the kernel
  // converts it.
  f64 v;
  if (dtype_is_float(dst_dtype) && uop_const_float(src, &v)) {
    return uop_const_of(dst_dtype, v);
  }

  u64 loc = heap_alloc(2);
  heap_set(loc + 0, src);
  heap_set(loc + 1, term_new(0, TAG_NUM, DT_INT32, dst_dtype));
  return term_new(0, TAG_UOP, UOP_CAST, loc);
}
