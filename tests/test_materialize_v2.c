// test_materialize_v2.c - g2a coverage: scheduler skeleton +
// topo-sort over realize boundaries.
//
// At this stage thvm_materialize doesn't emit kernels; it only
// runs realize_classify and topo-sorts the boundary set.  Tests
// inspect that order via materialize_boundary_count() /
// materialize_boundary_at().

#include "../src/thvm.c"
#include "test.h"

static u32 alloc_f32_tensor(u32 dim) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = dim;
  return tensor_alloc(CURRENT_BACKEND, s, DT_FP32);
}

static u32 alloc_f32_tensor2(u32 d0, u32 d1) {
  Shape s = {0};
  s.ndim    = 2;
  s.dims[0] = d0;
  s.dims[1] = d1;
  return tensor_alloc(CURRENT_BACKEND, s, DT_FP32);
}

static Term kernel_id_from_term(Term t) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_KERNEL) return 0;
  return heap_read(term_val(t) + 1);
}

int main(void) {
  thvm_init();

  // Shared-subexpression case: s = a + b appears as the source of
  // TWO distinct parents (left = MUL[s, c], right = MUL[s, d]); the
  // sink ADD merges them.  Both parents index s with the sink's range, so
  // the consumer-divergence walk keeps s fused (tinygrad indexing.py:
  // all_all_same) and the sink is the only boundary.  The consumer count
  // alone no longer realizes s (809c2a66).
  TEST_BEGIN("materialize-v2/shared-subexpr-fuses-into-sink");
  u32 ta = alloc_f32_tensor(4), tb = alloc_f32_tensor(4);
  u32 tc = alloc_f32_tensor(4), td = alloc_f32_tensor(4);
  Term a = term_new(0, TAG_TEN, DT_FP32, ta);
  Term b = term_new(0, TAG_TEN, DT_FP32, tb);
  Term c = term_new(0, TAG_TEN, DT_FP32, tc);
  Term d = term_new(0, TAG_TEN, DT_FP32, td);
  Term s     = uop_binary(UOP_ADD, a, b);
  Term left  = uop_binary(UOP_MUL, s, c);
  Term right = uop_binary(UOP_MUL, s, d);
  Term sink  = uop_binary(UOP_ADD, left, right);
  thvm_materialize(sink);
  CHECK_EQ(materialize_boundary_count(), 1u);
  CHECK_EQ(materialize_boundary_at(0), term_val(sink));

  // Divergent shared subexpression: the right parent reads s2 flipped, so the two
  // parents index it differently and s2 realizes.  It reads four buffers, too many
  // to read again in each parent (tinygrad schedule/rangeify.py:85), so it keeps
  // its own.  Expected: BOUNDARY_ORDER = [s2, sink_flip].
  TEST_BEGIN("materialize-v2/divergent-shared-subexpr-yields-two-boundaries");
  Term s2         = uop_binary(UOP_ADD, uop_binary(UOP_ADD, a, c), uop_binary(UOP_ADD, b, d));
  Term left_flip  = uop_binary(UOP_MUL, s2, b);
  Term right_flip = uop_binary(UOP_MUL, uop_flip(s2, 1), d);
  Term sink_flip  = uop_binary(UOP_ADD, left_flip, right_flip);
  thvm_materialize(sink_flip);
  CHECK_EQ(materialize_boundary_count(), 2u);
  CHECK_EQ(materialize_boundary_at(0), term_val(s2));
  CHECK_EQ(materialize_boundary_at(1), term_val(sink_flip));

  // Linear elementwise chain: each intermediate has consumers=1 and
  // is not REDUCE, so only the sink is a boundary.
  TEST_BEGIN("materialize-v2/linear-chain-yields-one-boundary");
  Term ab    = uop_binary(UOP_ADD, a, b);
  Term abc   = uop_binary(UOP_ADD, ab, c);
  Term sink2 = uop_binary(UOP_ADD, abc, d);
  thvm_materialize(sink2);
  CHECK_EQ(materialize_boundary_count(), 1u);
  CHECK_EQ(materialize_boundary_at(0), term_val(sink2));

  // REDUCE always realizes (rule c), even in the middle of a chain.
  // sum(a + b) -- the REDUCE is both root AND a REDUCE; the inner
  // ADD has consumers=1 and is not realized.
  TEST_BEGIN("materialize-v2/reduce-as-sole-boundary");
  Term sum_inner = uop_binary(UOP_ADD, a, b);
  Term reduced   = uop_reduce(REDUCE_SUM, 0, sum_inner);
  thvm_materialize(reduced);
  CHECK_EQ(materialize_boundary_count(), 1u);
  CHECK_EQ(materialize_boundary_at(0), term_val(reduced));

  // Same-kind REDUCE chain: uop_reduce merges REDUCE(REDUCE(x)) into one
  // multi-axis REDUCE over x when it is built (52549362), so the chain is
  // a single reduce and a single boundary.
  TEST_BEGIN("materialize-v2/same-kind-reduce-chain-merges");
  u32 tx = alloc_f32_tensor2(4, 8), ty = alloc_f32_tensor2(4, 8);
  Term x2    = uop_binary(UOP_ADD, term_new(0, TAG_TEN, DT_FP32, tx),
                                   term_new(0, TAG_TEN, DT_FP32, ty));
  Term row   = uop_reduce(REDUCE_SUM, 1, x2);
  Term total = uop_reduce(REDUCE_SUM, 0, row);
  CHECK_EQ(uop_reduce_src(total), x2);
  CHECK_EQ(uop_reduce_n_axes(total), 2u);
  thvm_materialize(total);
  CHECK_EQ(materialize_boundary_count(), 1u);
  CHECK_EQ(materialize_boundary_at(0), term_val(total));

  // Two REDUCEs of different kinds, a max then a sum, are not merged into one
  // but share a kernel, as in tinygrad: the max has one consumer and no range of
  // its own ends.  The max reads a stored tensor: over an elementwise value it
  // would realize that value (the maxpool-input rule).
  TEST_BEGIN("materialize-v2/reduces-of-two-kinds-share-a-kernel");
  Term inner_red = uop_reduce(REDUCE_MAX, 1, term_new(0, TAG_TEN, DT_FP32, tx));
  Term outer_red = uop_reduce(REDUCE_SUM, 0, inner_red);
  CHECK_EQ(uop_reduce_src(outer_red), inner_red);
  f32 xs[32];
  f32 want = 0.0f;
  for (u32 i = 0; i < 32; i++) {
    xs[i] = (f32)((i * 7u) % 32u);
  }
  for (u32 r = 0; r < 4; r++) {
    f32 m = xs[8 * r];
    for (u32 i = 1; i < 8; i++) {
      m = xs[8 * r + i] > m ? xs[8 * r + i] : m;
    }
    want += m;
  }
  CURRENT_BACKEND->buf_write(TENS[tx].buf_id, xs, sizeof(xs));
  Term two_kinds = thvm_materialize(outer_red);
  CHECK_EQ(materialize_boundary_count(), 1u);
  CHECK_EQ(materialize_boundary_at(0), term_val(outer_red));
  Term fired = term_resolve(thvm_realize(two_kinds));
  CHECK_EQ(term_tag(fired), TAG_TEN);
  f32 got = -1.0f;
  if (term_tag(fired) == TAG_TEN) {
    CURRENT_BACKEND->buf_read(TENS[term_val(fired)].buf_id, &got, sizeof(got));
  }
  CHECK(got == want);

  TEST_BEGIN("materialize-v2/repeated-inline-uop-lowers-once");
  thvm_free();
  thvm_init();
  u32 te0 = alloc_f32_tensor(4), te1 = alloc_f32_tensor(4);
  u32 te2 = alloc_f32_tensor(4), te3 = alloc_f32_tensor(4);
  Term e0 = term_new(0, TAG_TEN, DT_FP32, te0);
  Term e1 = term_new(0, TAG_TEN, DT_FP32, te1);
  Term e2 = term_new(0, TAG_TEN, DT_FP32, te2);
  Term e3 = term_new(0, TAG_TEN, DT_FP32, te3);
  Term sum01 = uop_binary(UOP_ADD, e0, e1);
  Term sum23 = uop_binary(UOP_ADD, e2, e3);
  Term tree = uop_binary(UOP_ADD, sum01, sum23);
  Term square = uop_binary(UOP_MUL, tree, tree);
  Term out = thvm_materialize(square);
  Term kid_term = kernel_id_from_term(out);
  CHECK_EQ(term_tag(kid_term), TAG_NUM);
  u32 kid = (u32)term_val(kid_term);
  CHECK_EQ(KERNELS[kid].n_inputs, 4u);
  // The canonical kernel representation is the lifted UOp DAG
  // (KERNELS[kid].cached_lift.store_root); the legacy per-op
  // program[] array no longer exists.
  CHECK(KERNELS[kid].cached_lift.store_root != 0);

  thvm_free();
  TEST_REPORT();
}
