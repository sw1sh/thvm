// The indices of a GATHER or SCATTER as int32, the width of a kernel address.
// tinygrad's one-hot compares a 64-bit index in 64 bits (_one_hot_along_dim,
// mixin/op.py:1005-1008), so one int32 does not hold is out of range: -1 here.
fn Term uop_index_i32(Term idx) {
  Term low = uop_cast(idx, DT_INT32);
  u32  dt  = DT_INT32;
  if (!term_dtype_in(idx, 0, &dt) || dtype_itemsize(dt) < 8) {
    return low;
  }
  return uop_where(uop_binary(UOP_CMPEQ, uop_cast(low, dt), idx), low,
                   uop_const(DT_INT32, (u32)-1));
}
