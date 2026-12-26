// test_simplify_ranges.c - uop_simplify_ranges, tinygrad's pm_split_ranges and
// pm_simplify_ranges (codegen/simplify.py:21-75) on a kernel's output ranges and
// a REDUCE's: an output range read modulo a divisor splits; adjacent ranges that
// every address reads row-major merge into one, a REDUCE's in any order; a
// transposed, broadcast or windowed read, which would need an IDIV or IMOD,
// keeps them apart.

#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"

static Term kc(u32 v) { return uop_const(DT_INT32, v); }

static Term affine2(Term a, u32 sa, Term b) {
  return uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, a, kc(sa)), b);
}

static Term buf(u32 inst, u32 numel) {
  u32 dims[1] = { numel };
  return uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, inst);
}

static u32 loop_count(Term root) {
  Term loops[MAX_AXES];
  return simplify_ranges_loops(root, loops, MAX_AXES);
}

static void test_row_major_copy_merges(void) {
  Term a0   = uop_range(0, KAX_LOOP, 256);
  Term a1   = uop_range(1, KAX_LOOP, 16);
  Term addr = affine2(a0, 16, a1);
  Term root = uop_store(buf(0, 4096), addr, uop_index_e(buf(1, 4096), addr));
  CHECK_EQ(loop_count(root), 2);
  Term out = uop_simplify_ranges(root);
  CHECK_EQ(loop_count(out), 1);
  CHECK(heap_read(term_val(out) + 1) == uop_range(0, KAX_LOOP, 4096));
}

static void test_transposed_read_keeps_ranges(void) {
  Term a0   = uop_range(0, KAX_LOOP, 256);
  Term a1   = uop_range(1, KAX_LOOP, 16);
  Term root = uop_store(buf(0, 4096), affine2(a0, 16, a1),
                        uop_index_e(buf(1, 4096), affine2(a1, 256, a0)));
  CHECK(uop_simplify_ranges(root) == root);
}

static void test_broadcast_read_keeps_ranges(void) {
  // out[a0, a1, a2] = in[a0, a2]: merging (a1, a2) leaves in's a2 = R % 8,
  // merging (a0, a1) leaves in's a0 = R / 8.
  Term a0   = uop_range(0, KAX_LOOP, 4);
  Term a1   = uop_range(1, KAX_LOOP, 8);
  Term a2   = uop_range(2, KAX_LOOP, 8);
  Term out  = uop_int_binary(UOP_IADD, affine2(a0, 64, uop_int_binary(UOP_IMUL, a1, kc(8))), a2);
  Term root = uop_store(buf(0, 256), out, uop_index_e(buf(1, 32), affine2(a0, 8, a2)));
  CHECK_EQ(loop_count(uop_simplify_ranges(root)), 3);
}

static void test_reduce_output_merges(void) {
  // out[a0, a1] = sum_k in[a0, a1, k]: the output ranges merge, the reduce
  // range stays.
  Term a0   = uop_range(0, KAX_LOOP,   256);
  Term a1   = uop_range(1, KAX_LOOP,   16);
  Term k    = uop_range(2, KAX_REDUCE, 32);
  Term row  = affine2(a0, 16, a1);
  Term red  = kernel_reduce(REDUCE_SUM, 2, uop_index_e(buf(1, 4096 * 32), affine2(row, 32, k)));
  Term root = uop_store(buf(0, 4096), row, red);
  Term out  = uop_simplify_ranges(root);
  CHECK_EQ(loop_count(out), 1);
  CHECK(heap_read(term_val(out) + 1) == uop_range(0, KAX_LOOP, 4096));
  Term v = heap_read(term_val(out) + 2);
  CHECK(term_ext(v) == UOP_REDUCE && uop_reduce_axis(v, 0) == 2);
}

// The sum over n ranges of in[r[0] * s[0] + ...], a product per range as in a
// materialized address, stored at out[a0]: the REDUCE after the pass.
static Term merged_reduce(Term a0, u32 n, Term const *ranges, u32 terms, Term const *r, u32 const *s) {
  Term at = uop_int_binary(UOP_IMUL, r[0], kc(s[0]));
  for (u32 i = 1; i < terms; i++) {
    at = uop_int_binary(UOP_IADD, at, uop_int_binary(UOP_IMUL, r[i], kc(s[i])));
  }
  Term red = uop_reduce_ranges(REDUCE_SUM, n, ranges, uop_index_e(buf(1, 1 << 20), at));
  return heap_read(term_val(uop_simplify_ranges(uop_store(buf(0, 64), a0, red))) + 2);
}

static void test_reduce_ranges_merge(void) {
  // out[a0] = sum_(k0, k1) in[a0, k0, k1] loops one range of 400, whichever of
  // the two the REDUCE names first.
  Term a0   = uop_range(0, KAX_LOOP, 64);
  Term k0   = uop_range(1, KAX_REDUCE, 20);
  Term k1   = uop_range(2, KAX_REDUCE, 20);
  Term at[3] = { a0, k0, k1 };
  u32  strides[3] = { 400, 20, 1 };
  Term order[2][2] = { { k0, k1 }, { k1, k0 } };
  Term red  = merged_reduce(a0, 2, order[0], 3, at, strides);
  CHECK_EQ(uop_reduce_n_axes(red), 1);
  CHECK(uop_reduce_range(red, 0) == uop_range(1, KAX_REDUCE, 400));
  CHECK_EQ(simplify_ranges_count_divmod(red), 0);
  red = merged_reduce(a0, 2, order[1], 3, at, strides);
  CHECK_EQ(uop_reduce_n_axes(red), 1);
  CHECK(uop_reduce_range(red, 0) == uop_range(1, KAX_REDUCE, 400));
}

static void test_split_reduce_ranges_merge(void) {
  // out[a0] = sum_(k0, k1, k2) in[k0, a0, k1, k2], a channel sum: k1 and k2
  // merge, k0 is apart from them.
  Term a0   = uop_range(0, KAX_LOOP, 64);
  Term k0   = uop_range(1, KAX_REDUCE, 8);
  Term k1   = uop_range(2, KAX_REDUCE, 20);
  Term k2   = uop_range(3, KAX_REDUCE, 20);
  Term at[4]     = { k0, a0, k1, k2 };
  u32  strides[4] = { 64 * 400, 400, 20, 1 };
  Term ranges[3] = { k0, k1, k2 };
  Term red  = merged_reduce(a0, 3, ranges, 4, at, strides);
  CHECK_EQ(uop_reduce_n_axes(red), 2);
  CHECK(uop_reduce_range(red, 0) == k0);
  CHECK(uop_reduce_range(red, 1) == uop_range(2, KAX_REDUCE, 400));
}

static void test_window_reduce_keeps_ranges(void) {
  // out[a0] = sum_(k0, k1) in[a0 + k0, k1] w[k0, k1], a window: in's row is
  // 28 long and the window's 5, so one range would need k0 = R / 5.
  Term a0   = uop_range(0, KAX_LOOP, 24);
  Term k0   = uop_range(1, KAX_REDUCE, 5);
  Term k1   = uop_range(2, KAX_REDUCE, 5);
  Term row  = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, a0, kc(28)), uop_int_binary(UOP_IMUL, k0, kc(28)));
  Term in   = uop_index_e(buf(1, 28 * 28), uop_int_binary(UOP_IADD, row, k1));
  Term w    = uop_index_e(buf(2, 25), affine2(k0, 5, k1));
  Term ranges[2] = { k0, k1 };
  Term red  = uop_reduce_ranges(REDUCE_SUM, 2, ranges, uop_binary(UOP_MUL, in, w));
  Term out  = uop_simplify_ranges(uop_store(buf(0, 64), a0, red));
  CHECK_EQ(uop_reduce_n_axes(heap_read(term_val(out) + 2)), 2);
}

static void test_mod_read_splits_range(void) {
  // out[a] = in[a % 16], a < 64: tinygrad's pm_split_ranges makes a an outer
  // 4 and an inner 16, which the read uses alone; no IDIV or IMOD is left, and
  // the merge does not undo the split, the read needing a divmod again.
  Term a    = uop_range(0, KAX_LOOP, 64);
  Term rd   = uop_int_binary(UOP_IMOD, a, kc(16));
  Term root = uop_store(buf(0, 64), a, uop_index_e(buf(1, 16), rd));
  CHECK_EQ(simplify_ranges_count_divmod(root), 1);
  Term out = uop_simplify_ranges(root);
  CHECK_EQ(loop_count(out), 2);
  CHECK_EQ(simplify_ranges_count_divmod(out), 0);
  Term inner = uop_range(1, KAX_LOOP, 16);
  Term load  = heap_read(term_val(out) + 2);
  CHECK(term_ext(load) == UOP_INDEX_E && heap_read(term_val(load) + 1) == inner);
}

int main(void) {
  thvm_init();
  TEST_BEGIN("mod_read_splits_range");       test_mod_read_splits_range();
  TEST_BEGIN("row_major_copy_merges");       test_row_major_copy_merges();
  TEST_BEGIN("transposed_read_keeps_ranges"); test_transposed_read_keeps_ranges();
  TEST_BEGIN("broadcast_read_keeps_ranges");  test_broadcast_read_keeps_ranges();
  TEST_BEGIN("reduce_output_merges");        test_reduce_output_merges();
  TEST_BEGIN("reduce_ranges_merge");         test_reduce_ranges_merge();
  TEST_BEGIN("split_reduce_ranges_merge");   test_split_reduce_ranges_merge();
  TEST_BEGIN("window_reduce_keeps_ranges");  test_window_reduce_keeps_ranges();
  TEST_REPORT();
}
