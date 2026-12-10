// codegen/axis.c - a kernel's axis types and extents, tinygrad's
// Scheduler.axis_types and full_shape (codegen/opt/postrange.py:31-33), read off
// the RANGE leaves of its lifted DAG.

// The axes in axis_id order, which materialize renumbers densely from 0, so slot
// i is axis i.  An output dimension merged into its neighbour or of extent 1 has
// no RANGE and no axis.  0 without a schedule or DAG, or past `cap`; the arrays
// take `cap` entries.
fn u32 axes_collect(KernelEntry const *ke, u8 *kax_out, u32 *extent_out,
                    u32 cap) {
  if (ke == NULL || ke->schedule == NULL || ke->cached_lift.store_root == 0
      || cap == 0) {
    return 0;
  }
  u32 axis_ids[MAX_AXES] = {0};
  u32 axis_types[MAX_AXES] = {0};
  u32 extents[MAX_AXES] = {0};
  u32 n = uop_dag_collect_axes(ke->cached_lift.store_root,
                               axis_ids, axis_types, extents,
                               MAX_AXES);
  if (n == 0 || n > cap) return 0;
  for (u32 i = 0; i < n; i++) {
    kax_out[i]    = (u8)axis_types[i];
    extent_out[i] = extents[i];
  }
  return n;
}
