// schedule/fuse_reduceop.c - a REDUCE of a same-kind REDUCE that nothing else
// reads becomes one REDUCE, so x.sum(2).sum(1) runs as x.sum((1, 2)).  Another
// reader makes the inner one a buffer that both read, as in tinygrad
// (codegen/rangeify.py:74-93 at 3f62a5df): fused, the value they share would be
// the summand, and a convolution's stored summand is every product it adds.

// The UOps that read loc: over every root while a realize runs, else below root.
static u32 fuse_reduceop_readers(Term root, u64 loc) {
  u32 n = xpass_readers(loc);
  if (n != 0) return n;
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  Term t;
  while ((t = uop_walk_pop(&w)) != 0) {
    u32 op = term_ext(t);
    if (op == UOP_KERNEL || op == UOP_BUFFER || op == UOP_BUFFERIZE) continue;
    int reads = 0;
    for (u8 i = 0; i < uop_arity((u8)op); i++) {
      Term c = term_resolve(heap_read(term_val(t) + i));
      reads |= term_tag(c) == TAG_UOP && term_val(c) == loc;
      uop_walk_push(&w, c);
    }
    n += (u32)reads;
  }
  uop_walk_free(&w);
  return n;
}

// 0 iff red is the second half of a pair split_reduceop made, which stays two.
fn int fuse_reduceop(Term root, Term red) {
  Term src;
  while (uop_reduce_is_tensor_of(src = term_resolve(uop_reduce_src(red)), uop_reduce_kind(red))) {
    if (uop_reduce_n_axes(red) + uop_reduce_n_axes(src) > uop_reduce_n_held(red)) return 0;
    if (fuse_reduceop_readers(root, term_val(src)) > 1) break;
    uop_reduce_fuse(red);
  }
  return 1;
}
