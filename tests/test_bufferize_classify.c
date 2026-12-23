// test_bufferize_classify.c - exercise the UOP realization
// classifier.  Builds small UOp graphs by hand (without going
// through materialize so the heap UOps are still raw) and asserts
// which nodes the classifier flags as realized.

#include "../src/thvm.c"
#include "test.h"
#include "tu_probes.h"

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

int main(void) {
  thvm_init();

  TEST_BEGIN("realize-classify/single-uop-root-realized");
  // Just one ADD over two TENs: only the root realizes.
  u32 ta = alloc_f32_tensor(3);
  u32 tb = alloc_f32_tensor(3);
  Term a = term_new(0, TAG_TEN, DT_FP32, ta);
  Term b = term_new(0, TAG_TEN, DT_FP32, tb);
  Term add = uop_binary(UOP_ADD, a, b);
  bufferize_classify(add);
  CHECK_EQ(bufferize_is_realized(add), 1);
  CHECK_EQ(bufferize_consumer_count(add), 0);
  CHECK(bufferize_reasons(add) & BUFFERIZE_REASON_ROOT);

  TEST_BEGIN("realize-classify/chain-only-root-realized");
  // (a + b) * c -- linear chain, single consumer at each step.
  // The ADD has 1 consumer (the MUL); the MUL is the root.
  // Expect: ADD not realized, MUL realized.
  u32 tc = alloc_f32_tensor(3);
  Term c = term_new(0, TAG_TEN, DT_FP32, tc);
  Term add2 = uop_binary(UOP_ADD, a, b);
  Term mul2 = uop_binary(UOP_MUL, add2, c);
  bufferize_classify(mul2);
  CHECK_EQ(bufferize_consumer_count(add2), 1);
  CHECK_EQ(bufferize_is_realized(add2), 0);
  CHECK_EQ(bufferize_is_realized(mul2), 1);
  CHECK(bufferize_reasons(mul2) & BUFFERIZE_REASON_ROOT);

  TEST_BEGIN("realize-classify/shared-subexpr-multi-consumer-realized");
  // shared = a + b; out = shared * shared (two distinct parents
  // would be needed to trigger multi-consumer; MUL[shared, shared]
  // dedups to one).  Build a real fan-out:
  //   shared = a + b
  //   left   = shared * c
  //   right  = shared * a
  //   root   = left + right
  // shared has 2 distinct UOp parents (left, right) -> realized.
  Term shared = uop_binary(UOP_ADD, a, b);
  Term left   = uop_binary(UOP_MUL, shared, c);
  Term right  = uop_binary(UOP_MUL, shared, a);
  Term root   = uop_binary(UOP_ADD, left, right);
  bufferize_classify(root);
  CHECK_EQ(bufferize_consumer_count(shared), 2);
  CHECK_EQ(bufferize_is_realized(shared), 1);
  CHECK(bufferize_reasons(shared) & BUFFERIZE_REASON_MULTI);
  // The single-consumer intermediates (left, right) are NOT
  // realized.
  CHECK_EQ(bufferize_is_realized(left), 0);
  CHECK_EQ(bufferize_is_realized(right), 0);
  // The root is always realized.
  CHECK_EQ(bufferize_is_realized(root), 1);
  CHECK(bufferize_reasons(root) & BUFFERIZE_REASON_ROOT);

  TEST_BEGIN("realize-classify/dup-child-counts-as-one-consumer");
  // MUL[x, x] where x is a UOp.  x is referenced by MUL's two
  // src slots but only counts as ONE consumer (the materializer
  // dedups identical inputs into one slot).
  Term x   = uop_binary(UOP_ADD, a, b);
  Term sq  = uop_binary(UOP_MUL, x, x);
  bufferize_classify(sq);
  CHECK_EQ(bufferize_consumer_count(x), 1);
  CHECK_EQ(bufferize_is_realized(x), 0);   // single consumer, not realized
  CHECK_EQ(bufferize_is_realized(sq), 1);

  // tinygrad seeds no REDUCE (schedule/indexing.py:29-49): the walk makes one a
  // buffer where its ranges end or its consumers' ranges differ.
  TEST_BEGIN("realize-classify/a-root-reduce-is-only-a-root");
  Term tmp     = uop_binary(UOP_ADD, a, b);
  Term reduced = uop_reduce(REDUCE_SUM, 0, tmp);
  bufferize_classify(reduced);
  CHECK_EQ(bufferize_is_realized(tmp), 0);
  CHECK_EQ(bufferize_is_realized(reduced), 1);
  CHECK_EQ(bufferize_reasons(reduced), BUFFERIZE_REASON_ROOT);

  TEST_BEGIN("realize-classify/a-reduce-mid-graph-is-no-seed");
  // ((a + b) reduced) * one: one is a tensor, not a broadcast scalar.
  Term one      = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(1));
  Term tmp2     = uop_binary(UOP_ADD, a, b);
  Term reduced2 = uop_reduce(REDUCE_SUM, 0, tmp2);
  Term out      = uop_binary(UOP_MUL, reduced2, one);
  bufferize_classify(out);
  CHECK_EQ(bufferize_is_realized(tmp2), 0);
  CHECK_EQ(bufferize_is_realized(reduced2), 0);
  CHECK_EQ(bufferize_is_realized(out), 1);

  TEST_BEGIN("realize-classify/non-uop-leaves-are-not-realized");
  // TAG_TEN leaves should never appear in the table.
  CHECK_EQ(bufferize_is_realized(a), 0);
  CHECK_EQ(bufferize_is_realized(b), 0);

  TEST_BEGIN("realize-classify/non-uop-root-leaves-table-empty");
  // A TAG_TEN root has nothing to schedule: classify clears the table.
  bufferize_classify(a);
  CHECK_EQ(BUFFERIZE_NODES_LEN, 0);

  TEST_BEGIN("realize-classify/a-reduce-read-twice-by-one-op-is-no-seed");
  Term rr    = uop_reduce(REDUCE_SUM, 0, a);
  Term rr_sq = uop_binary(UOP_MUL, rr, rr);
  bufferize_classify(rr_sq);
  CHECK_EQ(bufferize_is_realized(rr), 0);
  CHECK_EQ(bufferize_is_realized(rr_sq), 1);

  TEST_BEGIN("realize-classify/thvm-materialize-populates-table");
  // thvm_materialize must call realize_classify before its walk so
  // downstream passes can read the table.  Verify by clearing the
  // table (via a fresh thvm_init), running thvm_materialize on a
  // chain, and asserting the root is flagged realized.
  thvm_free();
  thvm_init();
  u32 ta2 = alloc_f32_tensor(3);
  u32 tb2 = alloc_f32_tensor(3);
  u32 tc2 = alloc_f32_tensor(3);
  Term aa = term_new(0, TAG_TEN, DT_FP32, ta2);
  Term bb = term_new(0, TAG_TEN, DT_FP32, tb2);
  Term cc = term_new(0, TAG_TEN, DT_FP32, tc2);
  Term aa_plus_bb = uop_binary(UOP_ADD, aa, bb);
  Term times_cc   = uop_binary(UOP_MUL, aa_plus_bb, cc);
  thvm_materialize(times_cc);
  // Root is realized; the chain intermediate is single-consumer.
  CHECK_EQ(bufferize_is_realized(times_cc), 1);
  CHECK_EQ(bufferize_consumer_count(aa_plus_bb), 1);

  TEST_BEGIN("realize-classify/a-reduce-read-through-a-broadcast-is-no-seed");
  // x + expand(reshape(sum(x) * s)): a BatchNorm mean when s is 1/N, and the
  // same shape with s a tensor.
  thvm_free();
  thvm_init();
  for (u32 tensor_scale = 0; tensor_scale < 2; tensor_scale++) {
    Term bx = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor2(2, 4));
    Term br = uop_reduce(REDUCE_SUM, 0, bx);
    Term bs = tensor_scale
        ? term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(4))
        : uop_expand(uop_const(DT_FP32, 0x3F000000u), 1, (u32[]){4});
    Term bm = uop_reshape(uop_binary(UOP_MUL, br, bs), 2, (u32[]){1, 4});
    Term bo = uop_binary(UOP_ADD, bx, uop_expand(bm, 2, (u32[]){2, 4}));
    bufferize_classify(bo);
    CHECK_EQ(bufferize_is_realized(br), 0);
    CHECK_EQ(bufferize_is_realized(bo), 1);
  }

  TEST_BEGIN("realize-classify/a-matmul-is-a-seed");
  // p times a vector, broadcast to p's rows, keeps its buffer for the GEMM
  // dispatch, the vector stored as a row or a column.  The rest are no matmul: row
  // by row products, p scaled, p squared, a sum, a maximum.
  {
    Term p   = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor2(4, 8));
    Term q   = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor2(4, 8));
    Term y   = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(4));
    Term col = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor2(8, 1));
    u32  row[2] = { 1, 8 }, all[2] = { 4, 8 }, swap[2] = { 1, 0 };
    Term v   = uop_expand(uop_reshape(term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(8)), 2, row), 2, all);
    Term w   = uop_expand(uop_permute(col, 2, swap), 2, all);
    Term src[8] = { uop_binary(UOP_MUL, p, v), uop_binary(UOP_MUL, w, p), uop_binary(UOP_MUL, p, q),
                    uop_binary(UOP_MUL, p, uop_expand(uop_const(DT_FP32, 2.0f), 2, all)),
                    uop_binary(UOP_MUL, p, p), uop_binary(UOP_ADD, p, v), uop_binary(UOP_ADD, p, q),
                    uop_binary(UOP_MUL, p, v) };
    for (u32 i = 0; i < 8; i++) {
      Term r = uop_reduce(i == 7 ? REDUCE_MAX : REDUCE_SUM, 1, src[i]);
      bufferize_classify(uop_binary(UOP_ADD, r, y));
      CHECK_EQ(bufferize_is_realized(r), i < 2);
      CHECK_EQ((bufferize_reasons(r) & BUFFERIZE_REASON_MATMUL) != 0, i < 2);
    }
  }

  TEST_BEGIN("realize-classify/packed-dtype-realize-stops");
  // No kernel computes or reads i4 / u4, so classify stops a realize of
  // one (a 0-d SUM too), of a CAST from one and of an i4 value inside a
  // kernel with thvm_fatal, which an armed caller catches.
  {
    Shape s4 = {0};
    s4.ndim    = 1;
    s4.dims[0] = 6;
    Term p = term_new(0, TAG_TEN, DT_INT4, tensor_alloc(CURRENT_BACKEND, s4, DT_INT4));
    Term q = term_new(0, TAG_TEN, DT_INT4, tensor_alloc(CURRENT_BACKEND, s4, DT_INT4));
    Term u = term_new(0, TAG_TEN, DT_UINT4, tensor_alloc(CURRENT_BACKEND, s4, DT_UINT4));
    Term f = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(6));
    Term packed[6] = {
      uop_binary(UOP_ADD, p, q), uop_reduce(REDUCE_SUM, 0, p), uop_unary(UOP_NEG, u),
      uop_cast(p, DT_FP32), uop_cast(uop_flip(u, 1u), DT_FP32),
      uop_cast(uop_cast(f, DT_INT4), DT_FP32),
    };
    for (u32 i = 0; i < 6; i++) {
      jmp_buf jb;
      int stopped = 0;
      thvm_heap_exhaust_jmp = &jb;
      thvm_heap_exhausted   = 0;
      if (setjmp(jb) != 0) {
        stopped = 1;
      } else {
        bufferize_classify(packed[i]);
      }
      thvm_heap_exhaust_jmp = NULL;
      CHECK_EQ(stopped, 1);
      CHECK_EQ(thvm_heap_exhausted, 1);
    }
    Term fa   = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(3));
    Term fb   = term_new(0, TAG_TEN, DT_FP32, alloc_f32_tensor(3));
    Term fadd = uop_binary(UOP_ADD, fa, fb);
    bufferize_classify(fadd);
    CHECK_EQ(bufferize_is_realized(fadd), 1);
    CHECK(bufferize_reasons(fadd) & BUFFERIZE_REASON_ROOT);
  }

  thvm_free();
  TEST_REPORT();
}
