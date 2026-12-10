// view/shape_numel.c - element count of a Shape (product of dims).

// The element count in 64 bits, each kvar dim at its upper bound: a host's or
// a derived shape is checked with it against KVAR_BASE before it is built.
fn u64 shape_numel_wide(u32 ndim, u32 const *dims) {
  u64 n = 1;
  for (u32 i = 0; i < ndim; i++) {
    n *= kvar_extent_static(dims[i]);
    if (n >= KVAR_BASE) {
      return KVAR_BASE;
    }
  }
  return n;
}

fn u32 shape_numel(Shape s) {
  u32 n = 1;
  // A symbolic (kvar) dim sizes at its upper bound (kvar_extent_static):
  // buffers + the dispatch shape are worst-case; the per-realize loop
  // count is the bound value (kvar_extent_runtime), read at execution.
  for (u32 i = 0; i < s.ndim; i++) n *= kvar_extent_static(s.dims[i]);
  return n;
}
