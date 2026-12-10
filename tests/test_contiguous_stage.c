// test_contiguous_stage.c - py's contiguous() is tinygrad's STAGE, a bare
// BUFFERIZE (no ranges): materialize_stage gives its src a buffer of its own,
// one kernel whose output every reader takes, and leaves a src that has storage
// already (a whole buffer, a pending write) as it is (schedule/prepare.py:
// 226-231).
#include "../src/thvm.c"
#include "test.h"

static Term mk_assign(Term dst, Term src) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, dst);
  heap_set(loc + 1, src);
  return term_new(0, TAG_UOP, UOP_ASSIGN, loc);
}

static Term ten4(float v) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = 4;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  float data[4] = {v, v, v, v};
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, sizeof data);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static float first(Term t) {
  float data[4] = {0};
  CPU_BACKEND.buf_read(TENS[(u32)term_val(term_resolve(t))].buf_id, data, sizeof data);
  return data[0];
}

static Term stage(Term t) {
  return uop_bufferize_new(t, UOP_SCOPE_GLOBAL, 0, 0, NULL);
}

int main(void) {
  thvm_init();

  TEST_BEGIN("contiguous-stage/root-is-one-kernel");
  {
    u32  k0 = KERNELS_NEXT;
    Term r  = thvm_realize(stage(uop_binary(UOP_MUL, ten4(3.0f), ten4(2.0f))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(term_tag(term_resolve(r)) == TAG_TEN);
    CHECK(first(r) == 6.0f);
    CHECK_EQ(KERNELS_NEXT - k0, 1);
  }

  TEST_BEGIN("contiguous-stage/readers-share-its-kernel");
  {
    // (x + 1) staged and read twice: the stage's kernel and the reader's, not one
    // kernel recomputing x + 1 inline.
    u32  k0 = KERNELS_NEXT;
    Term s  = stage(uop_binary(UOP_ADD, ten4(4.0f), ten4(1.0f)));
    Term r  = thvm_realize(uop_binary(UOP_ADD, s, uop_binary(UOP_MUL, s, ten4(2.0f))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 15.0f);
    CHECK_EQ(KERNELS_NEXT - k0, 2);
  }

  TEST_BEGIN("contiguous-stage/the-host-reads-its-buffer-after");
  {
    // tinygrad's becomes_map: the realize hands the stage's buffer to the host,
    // which reads it from then on without the stage's kernel.
    Term s = stage(uop_binary(UOP_MUL, ten4(2.5f), ten4(2.0f)));
    Term r = thvm_realize(uop_binary(UOP_ADD, s, ten4(1.0f)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 6.0f);
    Term from[4];
    Term to[4];
    u32  n = thvm_stage_lowered(from, to, 4);
    CHECK_EQ(n, 1);
    CHECK(term_val(from[0]) == term_val(s));
    CHECK(term_tag(to[0]) == TAG_TEN);
    u32  k0 = KERNELS_NEXT;
    Term r2 = thvm_realize(uop_binary(UOP_MUL, to[0], ten4(3.0f)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r2) == 15.0f);
    CHECK_EQ(KERNELS_NEXT - k0, 1);
  }

  TEST_BEGIN("contiguous-stage/a-root-view-reads-past-its-kernel");
  {
    // A plain view of the stage's output (py's sort ends in a flatten) at the
    // root: the stage's kernel runs before the realize reads it.
    u32  dims[2] = {2, 2};
    Term r = thvm_realize(uop_reshape(stage(uop_binary(UOP_MUL, ten4(3.0f), ten4(3.0f))), 2, dims));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(term_tag(term_resolve(r)) == TAG_TEN);
    CHECK(first(r) == 9.0f);
  }

  TEST_BEGIN("contiguous-stage/a-nested-write-of-it-copies-its-kernel-output");
  {
    // ASSIGN(d, STAGE(4 * 2)) read inside a graph: the write copies the stage's
    // output after its kernel runs, not the bytes before.
    Term d = ten4(0.0f);
    Term a = mk_assign(d, stage(uop_binary(UOP_MUL, ten4(4.0f), ten4(2.0f))));
    Term r = thvm_realize(uop_binary(UOP_ADD, a, ten4(1.0f)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 9.0f);
    CHECK(first(d) == 8.0f);
  }

  TEST_BEGIN("contiguous-stage/a-reader-and-a-write-share-it");
  {
    // One stage read by a MUL and written into d: the MUL's pass compiles the
    // stage's kernel, and the write reads that kernel's output after it runs.
    Term d = ten4(0.0f);
    Term s = stage(uop_binary(UOP_ADD, ten4(5.0f), ten4(1.0f)));
    Term r = thvm_realize(uop_binary(UOP_ADD, uop_binary(UOP_MUL, s, ten4(2.0f)), mk_assign(d, s)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 18.0f);
    CHECK(first(d) == 6.0f);
  }

  TEST_BEGIN("contiguous-stage/a-buffer-is-its-own");
  {
    Term x = ten4(5.0f);
    u32  k0 = KERNELS_NEXT;
    Term r = thvm_realize(stage(x));
    CHECK(term_resolve(r) == x);
    CHECK_EQ(KERNELS_NEXT - k0, 0);
  }

  TEST_BEGIN("contiguous-stage/a-pending-write-is-its-own");
  {
    // A stage of ASSIGN(d, 2 + 1) reads d once the write lands, and the write lands.
    Term d = ten4(0.0f);
    Term a = mk_assign(d, uop_binary(UOP_ADD, ten4(2.0f), ten4(1.0f)));
    Term r = thvm_realize(uop_binary(UOP_MUL, stage(a), ten4(2.0f)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 6.0f);
    CHECK(first(d) == 3.0f);
  }

  TEST_REPORT();
}
