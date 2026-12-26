// backend/cpu/buf_zero.c - Backend.buf_zero: zero a buffer's requested bytes.

fn void cpu_buf_zero(u32 buf_id) {
  if (buf_id == 0 || buf_id >= CPU_BUFS_NEXT || CPU_BUFS[buf_id].data == NULL) return;
  memset(CPU_BUFS[buf_id].data, 0, (size_t)CPU_BUFS[buf_id].req_nbytes);
}
