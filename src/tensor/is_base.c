// tensor/is_base.c - whether tensor `id` reads a whole buffer in its order.
fn int tensor_is_base(u32 id) {
  if (id == 0 || id >= TENS_NEXT) return 0;
  TenDesc const *td = &TENS[id];
  if (td->nviews != 0 || !td->view.contiguous || td->view.offset != 0) return 0;
  if (td->buf_id == 0 || td->backend == NULL || td->backend->buf_nbytes == NULL) return 1;
  u64 nbytes = td->backend->buf_nbytes(td->buf_id);
  u64 numel  = dtype_is_packed(td->dtype) ? nbytes * 2 : nbytes / dtype_itemsize(td->dtype);
  return numel == td->view.numel;
}
