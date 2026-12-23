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

// A 64-bit integer CONST keeps its whole value in a second heap cell, so an
// index constant past int32 (uop_index_const) and a fold over it are exact.
static void check_wide_consts(void) {
  i64 v = 0;

  TEST_BEGIN("const/int64-whole-value");
  CHECK(uop_const_int(uop_const64(DT_INT64, (1ULL << 40) + 3), &v));
  CHECK_EQ(v, ((i64)1 << 40) + 3);
  CHECK_EQ(uop_const_payload(uop_const64(DT_UINT64, UINT64_MAX)), UINT64_MAX);
  CHECK(uop_const_int(uop_const(DT_INT64, (u32)-5), &v));
  CHECK_EQ(v, -5);
  CHECK_EQ(uop_const(DT_INT64, (u32)-5), uop_const64(DT_INT64, (u64)(i64)-5));

  TEST_BEGIN("const/high-bits-tell-consts-apart");
  CHECK(uop_const64(DT_INT64, 1ULL << 32) != uop_const64(DT_INT64, 0));
  CHECK_EQ(uop_const64(DT_INT64, 1ULL << 32), uop_const64(DT_INT64, 1ULL << 32));

  TEST_BEGIN("const/index-const-width");
  CHECK_EQ(uop_index_const(7), uop_const(DT_INT32, 7));
  CHECK_EQ(uop_index_const(INT32_MIN), uop_const(DT_INT32, (u32)INT32_MIN));
  CHECK_EQ(term_ext(heap_read(term_val(uop_index_const((i64)INT32_MAX + 1)))), DT_INT64);
  CHECK_EQ(term_ext(heap_read(term_val(uop_index_const((i64)INT32_MIN - 1)))), DT_INT64);

  TEST_BEGIN("const/fold-exact-past-int32");
  CHECK(uop_const_int(uop_int_binary(UOP_IADD, uop_index_const(INT32_MAX), uop_index_const(1)), &v));
  CHECK_EQ(v, (i64)INT32_MAX + 1);
  Term sq = uop_int_binary(UOP_IMUL, uop_index_const(1 << 20), uop_index_const(1 << 20));
  CHECK(uop_const_int(sq, &v));
  CHECK_EQ(v, (i64)1 << 40);
  CHECK_EQ(uop_int_binary(UOP_ISUB, sq, uop_index_const((i64)1 << 40)), uop_const(DT_INT32, 0));

  TEST_BEGIN("const/fold-narrow-wraps-in-its-dtype");
  CHECK_EQ(uop_int_binary(UOP_IADD, uop_const(DT_UINT8, 255), uop_const(DT_UINT8, 1)),
           uop_const(DT_UINT8, 0));
  CHECK_EQ(uop_int_binary(UOP_IADD, uop_const(DT_UINT32, 0xFFFFFFFFu), uop_const(DT_UINT32, 1)),
           uop_const(DT_UINT32, 0));

  // tinygrad renderer/cstyle.py:36-37.
  check_render("render/int64-const", uop_const64(DT_INT64, 1ULL << 33), CG_TARGET_C, "8589934592ll");
  check_render("render/int64-negative", uop_const(DT_INT64, (u32)-5), CG_TARGET_C, "-5ll");
  check_render("render/int64-min", uop_const64(DT_INT64, 1ULL << 63), CG_TARGET_C,
               "(-9223372036854775807ll-1)");
  check_render("render/uint64-max", uop_const64(DT_UINT64, UINT64_MAX), CG_TARGET_C,
               "18446744073709551615ull");
}

// x + c over int64 or uint64 elements, c past 32 bits, run on the CPU.
static void check_wide_add(char const *name, u32 dtype, u64 c) {
  TEST_BEGIN(name);
  u64 v[8];
  for (u32 i = 0; i < 8; i++) {
    v[i] = i;
  }
  Shape s   = {0};
  s.ndim    = 1;
  s.dims[0] = 8;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, dtype);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, sizeof v);
  u32 const one[1]  = { 1 };
  u32 const dims[1] = { 8 };
  Term cc   = uop_expand(uop_reshape(uop_const64(dtype, c), 1, one), 1, dims);
  Term done = term_resolve(thvm_realize(uop_binary(UOP_ADD, term_new(0, TAG_TEN, dtype, tid), cc)));
  CHECK(term_tag(done) == TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  u64 got[8];
  TENS[term_val(done)].backend->buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
  u32 bad = 0;
  for (u32 i = 0; i < 8; i++) {
    bad += got[i] != c + i;
  }
  if (bad != 0) {
    fprintf(stderr, "  %s: %u of 8 wrong, got[1] = %llu\n", name, bad, (unsigned long long)got[1]);
  }
  CHECK_EQ(bad, 0);
}

// 2 * (first + i * step) for i < 16 read back from a kernel over `in`.
static void check_double(char const *name, Term in, u32 first, i32 step) {
  TEST_BEGIN(name);
  Term done = term_resolve(thvm_realize(uop_binary(UOP_ADD, in, in)));
  CHECK(term_tag(done) == TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  u8 got[16];
  TENS[term_val(done)].backend->buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
  u32 bad = 0;
  for (i32 i = 0; i < 16; i++) {
    bad += got[i] != (u8)(2 * ((i32)first + i * step));
  }
  if (bad != 0) {
    fprintf(stderr, "  %s: %u of 16 wrong, got[0] = %u\n", name, bad, got[0]);
  }
  CHECK_EQ(bad, 0);
}

// A realized buffer of 2^31 + 16 bytes, written only at its tail, so it costs a
// few pages (they fault in on first touch, src/backend/cpu/buf_alloc.c).  A
// SHRINK of the tail is an alias at offset 2^31 and a flip of the buffer one at
// 2^31 + 15, stride -1 (View's i64 fields); a kernel over an alias composes its
// offset into the address, where an i32 offset was negative.
static void check_tail_alias(void) {
  u32 const n = (1u << 31) + 16;
  Shape     s = {0};
  s.ndim      = 1;
  s.dims[0]   = n;
  u32 tid     = tensor_alloc(&CPU_BACKEND, s, DT_UINT8);
  u8 *data    = (u8 *)CPU_BUFS[TENS[tid].buf_id].data;
  for (u32 i = 0; i < 16; i++) {
    data[(1u << 31) + i] = (u8)(i + 1);
  }
  Term src   = term_new(0, TAG_TEN, DT_UINT8, tid);
  u32  be[2] = { 1u << 31, n };
  TEST_BEGIN("view/shrink-alias-offset-past-2^31");
  u32 tail = view_resolve(uop_shrink(src, 1, be));
  CHECK(tail != 0);
  TEST_BEGIN("view/flip-alias-offset-past-2^31");
  u32 flip = view_resolve(uop_flip(src, 1));
  CHECK(flip != 0);
  if (tail == 0 || flip == 0) {
    return;
  }
  CHECK_EQ(TENS[tail].buf_id, TENS[tid].buf_id);
  CHECK_EQ(TENS[tail].view.offset, (i64)1 << 31);
  CHECK_EQ(TENS[flip].view.offset, ((i64)1 << 31) + 15);
  CHECK_EQ(TENS[flip].view.strides[0], (i64)-1);
  u32 const head[2] = { 0, 16 };
  check_double("cpu/kernel-reads-tail-alias", term_new(0, TAG_TEN, DT_UINT8, tail), 1, 1);
  check_double("cpu/kernel-reads-flip-alias", uop_shrink(term_new(0, TAG_TEN, DT_UINT8, flip), 1, head), 16, -1);
}

int main(void) {
  // check_tail_alias allocates 2^31 + 16 bytes, past the default single-buffer
  // ceiling, which is read once, at the first allocation.
  setenv("THVM_MAX_BUF_BYTES", "0", 1);
  thvm_init();

  check_wide_consts();
  check_wide_add("cpu/int64-add-past-32-bits", DT_INT64, (1ULL << 40) + 3);
  check_wide_add("cpu/uint64-add-past-63-bits", DT_UINT64, (1ULL << 63) + 5);
  Tensor f = nn_full((double)((1LL << 40) + 3), DT_INT64, (Shape){ .ndim = 1, .dims = { 4 } });
  TEST_BEGIN("nn/full-int64-keeps-high-bits");
  i64  fv = 0;
  Term fc = f.t;
  while (term_tag(fc) == TAG_UOP && (term_ext(fc) == UOP_EXPAND || term_ext(fc) == UOP_RESHAPE)) {
    fc = heap_read(term_val(fc));
  }
  CHECK(uop_const_int(fc, &fv));
  CHECK_EQ(fv, ((i64)1 << 40) + 3);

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

  // Metal's compiler misreads an int32 index that descends along a loop, so
  // there it computes in int64; what ascends, or reads a value, keeps int32.
  Term down = uop_int_node(UOP_ISUB, uop_const(DT_INT32, 3), a1);
  Term back = uop_int_node(UOP_IADD, a1, uop_const(DT_INT32, (u32)-1));
  Term val  = uop_index_e(uop_buffer(UOP_SCOPE_GLOBAL, DT_INT32, 1, &(u32){ 64 }), a1);
  check_render("render/c-descending", down, CG_TARGET_C, "((int)(3) - (int)(a1))");
  check_render("render/cuda-descending", down, CG_TARGET_CUDA, "((int)(3) - (int)(a1))");
  check_render("render/metal-descending", down, CG_TARGET_METAL, "((long)(3) - (long)(a1))");
  check_render("render/metal-negative-offset", back, CG_TARGET_METAL, "((long)(a1) + (long)(-1))");
  check_render("render/metal-over-descending", uop_int_node(UOP_IADD, small, down), CG_TARGET_METAL,
               "((long)((((int)(a0) * (int)(64)) + (int)(a1))) + ((long)(3) - (long)(a1)))");
  check_render("render/metal-ascending", small, CG_TARGET_METAL, "(((int)(a0) * (int)(64)) + (int)(a1))");
  TEST_BEGIN("render/metal-value-difference");
  CHECK(strstr(render(uop_int_node(UOP_ISUB, val, a1), CG_TARGET_METAL), "long") == NULL);

  // A kvar is KVAR_BASE | id; an extent or begin past 2^31 is a literal, and a
  // packed end pack(begin) + T stays a kvar.
  TEST_BEGIN("kvar/literal-past-2^31");
  CHECK(!kvar_extent_is_var(1u << 31));
  CHECK(!kvar_extent_is_var((1u << 31) + 16));
  CHECK_EQ(kvar_extent_static((1u << 31) + 16), (1u << 31) + 16);
  CHECK(kvar_extent_is_var(kvar_pack_extent(3)));
  CHECK_EQ(kvar_extent_var_id(kvar_pack_extent(3)), 3);
  CHECK(kvar_extent_is_var(kvar_pack_extent(3) + 4096));
  CHECK_EQ((kvar_pack_extent(3) + 4096) - kvar_pack_extent(3), 4096);

  // The index of each window, run on the CPU.
  u32 rows = (1u << 19) + 1;
  check_slice("cpu/head", rows, 0);
  check_slice("cpu/below-2^31", rows, (1u << 31) - COLS);
  check_slice("cpu/across-2^31", rows, (1u << 31) - COLS / 2);
  check_slice("cpu/from-2^31", rows, 1u << 31);
  check_tail_alias();

  // A shape of KVAR_BASE elements or more fails instead of wrapping: a pool
  // window of 46341 over 2 * 46341 - 1 (a cumulative op's) unfolds to about
  // 2^32, a reshape of 2^16 x 2^16 holds 2^32.
  TEST_BEGIN("nn/pool-past-kvar-base-fails");
  u32 one = 1, win = 46341;
  Tensor xs = nn_full(1.0, DT_FP32, (Shape){ .ndim = 1, .dims = { 2 * 46341 - 1 } });
  CHECK(nn_pool(xs, 1, &win, &one, &one).t == 0);
  win = 40000;
  Tensor xm = nn_full(1.0, DT_FP32, (Shape){ .ndim = 1, .dims = { 2 * 40000 - 1 } });
  CHECK(nn_pool(xm, 1, &win, &one, &one).t != 0);
  TEST_BEGIN("nn/call-reshape-past-kvar-base-fails");
  Tensor row = nn_full(1.0, DT_FP32, (Shape){ .ndim = 2, .dims = { 1, 1u << 16 } });
  i32 ok_mv[3]  = { UOP_EXPAND, 1 << 4, 1 << 16 };
  i32 big_mv[3] = { UOP_EXPAND, 1 << 16, 1 << 16 };
  CHECK(nn_call(NN_OP_MOVE, &row, 1, ok_mv, 3, NULL, 0).t != 0);
  CHECK(nn_call(NN_OP_MOVE, &row, 1, big_mv, 3, NULL, 0).t == 0);
  i32 full[3] = { DT_FP32, 1 << 16, 1 << 16 };
  double one_d = 1.0;
  CHECK(nn_call(NN_OP_FULL, NULL, 0, full, 3, &one_d, 1).t == 0);

  thvm_free();
  TEST_REPORT();
}
