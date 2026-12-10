// test_index_wide.c - an index node whose value can leave int32 renders in
// int64, as tinygrad's select_dtype lowers it (uop/ops.py:1655-1659 at
// 365f87a8a).
//
// The renderer printed every index node as C `int`.  A 4096-element tensor
// expanded to 2**31 + 4096 elements and flattened reads element
// (lo + i) % 4096 of the input; for lo = 2**31 - 2048 the rendered
// `(i + 2147481600) % 4096` overflowed int, which C leaves undefined, wrapped
// negative and loaded before the buffer.  Now a node whose bounds
// (uop_int_bounds) leave int32, and every node over it, computes in
// `long long` (`long` on Metal); a node within int32 renders as before.

#include "../src/thvm.c"
#include "test.h"

#define COLS 4096u

static char *render(Term t, cg_target target) {
  static char buf[4096];
  memset(buf, 0, sizeof buf);
  FILE *fp = fmemopen(buf, sizeof buf - 1, "w");
  cg_target saved = RMU_TARGET;
  RMU_TARGET = target;
  rmu_emit_term(t, fp);
  RMU_TARGET = saved;
  fclose(fp);
  return buf;
}

static void check_render(char const *name, Term t, cg_target target, char const *want) {
  TEST_BEGIN(name);
  char const *got = render(t, target);
  if (strcmp(got, want) != 0) {
    fprintf(stderr, "  %s:\n    got  %s\n    want %s\n", name, got, want);
  }
  CHECK(strcmp(got, want) == 0);
}

// x[lo:lo+COLS] of arange(COLS) expanded to rows x COLS and flattened.
static void check_slice(char const *name, u32 rows, u32 lo) {
  TEST_BEGIN(name);
  f32 v[COLS];
  for (u32 i = 0; i < COLS; i++) {
    v[i] = (f32)i;
  }
  Shape s   = {0};
  s.ndim    = 1;
  s.dims[0] = COLS;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, sizeof v);
  u32 const one_row[2] = { 1, COLS };
  u32 const grid[2]    = { rows, COLS };
  u32 const flat[1]    = { rows * COLS };
  u32 const window[2]  = { lo, lo + COLS };
  Term x    = term_new(0, TAG_TEN, DT_FP32, tid);
  Term expr = uop_shrink(uop_reshape(uop_expand(uop_reshape(x, 2, one_row), 2, grid), 1, flat), 1, window);
  u32  k0   = KERNELS_NEXT;
  Term done = term_resolve(thvm_realize(expr));
  u32  k1   = KERNELS_NEXT;
  CHECK(term_tag(done) == TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  u32 out = (u32)term_val(done);
  CHECK_EQ(TENS[out].view.numel, COLS);
  f32 got[COLS];
  TENS[out].backend->buf_read(TENS[out].buf_id, got, sizeof got);
  u32 bad = 0;
  for (u32 i = 0; i < COLS; i++) {
    bad += got[i] != (f32)((lo + i) % COLS);
  }
  if (bad != 0) {
    fprintf(stderr, "  %s: %u of %u elements wrong\n", name, bad, COLS);
  }
  CHECK_EQ(bad, 0);
  for (u32 kid = k0; kid < k1; kid++) {
    if (!cpu_jit_walker_only()) {
      CHECK_EQ(cg_kernel_dispatch_kind(kid), KDISPATCH_JIT);
    }
  }
}

int main(void) {
  thvm_init();

  Term a0 = uop_range(0, KAX_LOOP, COLS);
  Term a1 = uop_range(1, KAX_LOOP, 64);

  // Within int32: unchanged.
  Term small = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, a0, uop_const(DT_INT32, 64)), a1);
  check_render("render/int32-unchanged", small, CG_TARGET_C, "(((int)(a0) * (int)(64)) + (int)(a1))");

  // (a0 + 2147481600) % 4096: the sum reaches 2**31 + 2047, so it and the
  // remainder over it compute in int64, though the remainder fits int32.
  // Built as a node: the simplifier reduces the constant first
  // (th.splitconst.mod), which keeps the index in int32.
  Term sum  = uop_int_binary(UOP_IADD, a0, uop_const(DT_INT32, 2147481600u));
  Term wrap = uop_int_node(UOP_IMOD, sum, uop_const(DT_INT32, COLS));
  check_render("render/c-simplified", uop_int_binary(UOP_IMOD, sum, uop_const(DT_INT32, COLS)), CG_TARGET_C,
               "(((int)(a0) + (int)(2048)) % (int)(4096))");
  check_render("render/c-wide", wrap, CG_TARGET_C,
               "(((long long)(a0) + (long long)(2147481600)) % (long long)(4096))");
  check_render("render/cuda-wide", wrap, CG_TARGET_CUDA,
               "(((long long)(a0) + (long long)(2147481600)) % (long long)(4096))");
  check_render("render/metal-wide", wrap, CG_TARGET_METAL,
               "(((long)(a0) + (long)(2147481600)) % (long)(4096))");

  // A node within int32 under a wide one is cast, not rebuilt.
  Term mixed = uop_int_binary(UOP_IADD, small, uop_const(DT_INT32, 2147483000u));
  check_render("render/int32-operand-of-wide", mixed, CG_TARGET_C,
               "((long long)((((int)(a0) * (int)(64)) + (int)(a1))) + (long long)(2147483000))");

  // The index of each window, run on the CPU.
  u32 rows = (1u << 19) + 1;
  check_slice("cpu/head", rows, 0);
  check_slice("cpu/below-2^31", rows, (1u << 31) - COLS);
  check_slice("cpu/across-2^31", rows, (1u << 31) - COLS / 2);

  thvm_free();
  TEST_REPORT();
}
