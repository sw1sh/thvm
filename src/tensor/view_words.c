// tensor/view_words.c - the views tensor `id` reads its buffer through, outermost
// first, each as ndim offset dims.. strides..: equal words, equal reads.  The
// number of words written to out[cap].
fn u32 tensor_view_words(u32 id, i64 *out, u32 cap) {
  if (id == 0 || id >= TENS_NEXT) return 0;
  TenDesc const *td = &TENS[id];
  u32 n = 0;
  for (u32 v = 0; v <= td->nviews && n + 2 + 2 * MAX_DIM <= cap; v++) {
    View const *w = v == 0 ? &td->view : &td->prior_views[td->nviews - v];
    out[n++] = w->shape.ndim;
    out[n++] = w->offset;
    for (u32 d = 0; d < w->shape.ndim; d++) out[n++] = w->shape.dims[d];
    for (u32 d = 0; d < w->shape.ndim; d++) out[n++] = w->strides[d];
  }
  return n;
}
