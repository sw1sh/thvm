// tensor/assign.c - write one tensor's elements into another's buffer.
//
// tensor_assign(dst, src, off) writes src's view.numel elements into
// dst's elements, the first at buffer element `off`: a weight update
// writes the whole buffer at 0, a KV-cache append one row of the cache,
// and a dst view that is not one run (a column, a block, a transpose)
// each element where its strides put it.  Matching
// dtypes copy the storage bytes, so every dtype's bit patterns survive
// (NaN payloads, subnormals, packed nibbles).  Differing dtypes store
// each value at dst's dtype as a CAST kernel stores it, through the CPU
// walker's loads and stores (uwalk_load_* / uwalk_store_* in
// backend/cpu/uop_walk.c, so an fp8 dst saturates like a kernel store).
// tinygrad casts a weak (Python-scalar) value to the target dtype
// before it assigns and raises on any other mismatch (tensor.py:243-244
// at 365f87a8a); a fired ASSIGN cannot tell the two apart, so it
// converts both.
//
// Same backend and dtype: the backend's native copy.  Otherwise a host
// round trip that reads through src's backend and writes through dst's,
// the memcpy a cross-device COPY lowers to (tinygrad engine/realize.py
// exec_copy).  Returns 0 once dst is written, -1 if a host buffer could
// not be allocated or the backend refused a write.

// Each value leaves src in src's own lane, as a CAST kernel reads it: a
// float as a double, which a bool dst tests for != 0 and an int dst
// truncates; an int or bool as an i64, which a float dst rounds once (a
// u64 from its unsigned value).  Packed nibbles have no walker load or
// store; their values are small integers, which f32 holds exactly.
static int tensor_assign_convert(void *dst, u32 ddt, void *src, u32 sdt, u32 n) {
  if (dtype_is_packed(ddt) || dtype_is_packed(sdt)) {
    f32 *tmp = (f32 *)malloc((size_t)n * sizeof(f32));
    if (tmp == NULL) {
      return -1;
    }
    to_fp32_lane(tmp, src, sdt, n);
    from_fp32_lane(dst, ddt, tmp, n);
    free(tmp);
    return 0;
  }
  for (u32 i = 0; i < n; i++) {
    if (dtype_is_float(sdt)) {
      uwalk_store_f64(dst, i, ddt, uwalk_load_f64(src, i, sdt));
    } else if (sdt == DT_UINT64 && dtype_is_float(ddt)) {
      u64 u = ((u64 *)src)[i];
      uwalk_store_f64(dst, i, ddt, (ddt == DT_FP64) ? (double)u : (double)(f32)u);
    } else {
      uwalk_store_i64(dst, i, ddt, uwalk_load_i64(src, i, sdt));
    }
  }
  return 0;
}

// Merge n packed nibbles `vals` (low nibble first) into dst's storage from
// element `off` on.  A byte the range starts or ends inside keeps its
// other nibble, which belongs to a neighbouring element.
static int tensor_assign_nibbles(TenDesc *dd, u64 off, u8 const *vals, u32 n) {
  u64 first = off >> 1;
  u64 end   = (off + n + 1) >> 1;
  u8 *bytes = (u8 *)malloc((size_t)end);
  if (bytes == NULL) {
    return -1;
  }
  dd->backend->buf_read(dd->buf_id, bytes, end);
  for (u32 k = 0; k < n; k++) {
    u8  v = (u8)((vals[k >> 1] >> ((k & 1u) * 4u)) & 0x0Fu);
    u64 p = off + k;
    u8 *b = &bytes[p >> 1];
    *b = (p & 1u) ? (u8)((*b & 0x0Fu) | (u8)(v << 4)) : (u8)((*b & 0xF0u) | v);
  }
  int rc = dd->backend->buf_write_at(dd->buf_id, first, bytes + first, end - first);
  free(bytes);
  return rc;
}

// 1 when dst's elements are one run of its buffer in row-major order (a
// whole buffer, a row, a KV-cache row): size-1 axes aside, each stride is
// the product of the extents inside it.
static int tensor_assign_is_run(TenDesc const *dd) {
  if (dd->nviews != 0) {
    return 0;
  }
  if (dd->view.contiguous) {
    return 1;
  }
  i64 inner = 1;
  for (i32 a = (i32)dd->view.shape.ndim - 1; a >= 0; a--) {
    u32 d = kvar_extent_static(dd->view.shape.dims[a]);
    if (d == 1) {
      continue;
    }
    if (dd->view.strides[a] != inner) {
      return 0;
    }
    inner *= d;
  }
  return 1;
}

// The buffer element dst's k-th element lands on: through the view's
// strides from element `off` (a KV-cache append's live row in place of
// view.offset), or through the view chain.
static u64 tensor_assign_target(TenDesc const *dd, u64 off, u32 k) {
  if (dd->nviews != 0) {
    return tendesc_strided_index(dd, k);
  }
  i64 acc = (i64)off;
  u32 rem = k;
  for (i32 a = (i32)dd->view.shape.ndim - 1; a >= 0; a--) {
    u32 d = kvar_extent_static(dd->view.shape.dims[a]);
    acc += (i64)(rem % d) * dd->view.strides[a];
    rem /= d;
  }
  return (u64)acc;
}

// Write n values at dst's dtype to their targets through dst's view, one
// buf_write_at per run of consecutive targets: a column is one write per
// row, a block one per row of the block.  view_resolve gives packed
// nibble dtypes no view, so none reaches here.
static int tensor_assign_scatter(TenDesc *dd, u64 off, u8 const *vals, u32 n) {
  if (dtype_is_packed(dd->dtype)) {
    return -1;
  }
  u64 esz = dtype_storage_bytes(dd->dtype, 1);
  u32 k   = 0;
  while (k < n) {
    u64 t0  = tensor_assign_target(dd, off, k);
    u32 len = 1;
    while (k + len < n && tensor_assign_target(dd, off, k + len) == t0 + len) {
      len++;
    }
    if (dd->backend->buf_write_at(dd->buf_id, t0 * esz, vals + (u64)k * esz, (u64)len * esz) != 0) {
      return -1;
    }
    k += len;
  }
  return 0;
}

// Write src's elements into dst's elements, which start at buffer element
// `dst_off`: the bytes when the dtypes match, the values at dst's dtype
// when they differ.  A dst that is not one run of its buffer (a column, a
// block, a transpose, a flip) takes each element where its view puts it,
// as tinygrad's STORE through a view.  0 on success.  ASSIGN and its JIT
// replay both write this way.
fn int tensor_assign(u32 dst_id, u32 src_id, u64 dst_off) {
  TenDesc *dd       = &TENS[dst_id];
  TenDesc *sd       = &TENS[src_id];
  u32      numel    = dd->view.numel;
  u64      nbytes   = dtype_storage_bytes(dd->dtype, numel);
  u64      byte_off = dtype_storage_bytes(dd->dtype, dst_off);
  int      same     = (dd->dtype == sd->dtype);
  int      run      = tensor_assign_is_run(dd);
  int      nibbles  = dtype_is_packed(dd->dtype) && ((dst_off | numel) & 1u);
  if (run && same && !nibbles && dd->backend == sd->backend) {
    if (dd->backend->buf_copy_at != NULL
        && dd->backend->buf_copy_at(dd->buf_id, byte_off, sd->buf_id, nbytes) == 0) {
      return 0;
    }
    if (byte_off == 0 && dd->backend->buf_copy != NULL
        && dd->backend->buf_copy(dd->buf_id, sd->buf_id, nbytes) == 0) {
      return 0;
    }
  }
  u64   sbytes = dtype_storage_bytes(sd->dtype, numel);
  void *in     = malloc((size_t)sbytes);
  void *out    = same ? in : malloc((size_t)nbytes);
  int   rc     = -1;
  if (in != NULL && out != NULL) {
    sd->backend->buf_read(sd->buf_id, in, sbytes);
    if (same || tensor_assign_convert(out, dd->dtype, in, sd->dtype, numel) == 0) {
      if (!run) {
        rc = tensor_assign_scatter(dd, dst_off, (u8 const *)out, numel);
      } else if (nibbles) {
        rc = tensor_assign_nibbles(dd, dst_off, (u8 const *)out, numel);
      } else {
        rc = dd->backend->buf_write_at(dd->buf_id, byte_off, out, nbytes);
      }
    }
  }
  if (out != in) {
    free(out);
  }
  free(in);
  return rc;
}
