// test_packed_int4.c - packed int4 / uint4 tensors compute: a kernel reads them,
// holds their values wrapped to 4 bits, and writes them two to a byte
// (schedule/lower_packed.c).  Every result is checked against plain C, and
// THVM_CPU_JIT_WARMUP=1000000000 runs the same checks in the UOp walker.
#include "../src/thvm.c"
#include "test.h"

#define N 35   // odd, so the last byte holds one value

static u32 numel_of(Shape s) {
  u32 n = 1;
  for (u32 i = 0; i < s.ndim; i++) n *= s.dims[i];
  return n;
}

static i32 wrap4(u32 dt, i32 v) {
  v &= 15;
  return dt == DT_INT4 && v > 7 ? v - 16 : v;
}

static Term ten(u32 dt, Shape s, i32 const *v) {
  u32 n   = numel_of(s);
  u32 tid = tensor_alloc(&CPU_BACKEND, s, dt);
  if (dtype_is_packed(dt)) {
    u8 bytes[N] = {0};
    for (u32 i = 0; i < n; i++) bytes[i / 2] |= (u8)((v[i] & 15) << (4 * (i % 2)));
    CPU_BACKEND.buf_write(TENS[tid].buf_id, bytes, (n + 1) / 2);
  } else {
    f32 f[N];
    for (u32 i = 0; i < n; i++) f[i] = (f32)v[i];
    CPU_BACKEND.buf_write(TENS[tid].buf_id, f, n * sizeof(f32));
  }
  return term_new(0, TAG_TEN, dt, tid);
}

// `t` realized: a tensor of dtype dt and shape s holding want.
static void check_ten(Term t, u32 dt, Shape s, i32 const *want) {
  t = term_resolve(t);
  CHECK_EQ(term_tag(t), TAG_TEN);
  if (term_tag(t) != TAG_TEN) return;
  TenDesc const *d = &TENS[(u32)term_val(t)];
  u32 n = numel_of(s);
  CHECK_EQ(d->dtype, dt);
  CHECK_EQ(d->view.shape.ndim, s.ndim);
  for (u32 i = 0; i < s.ndim; i++) CHECK_EQ(d->view.shape.dims[i], s.dims[i]);
  u8 raw[N * 4] = {0};
  CPU_BACKEND.buf_read(d->buf_id, raw, dtype_storage_bytes(dt, n));
  for (u32 i = 0; i < n; i++) {
    i32 got = dt == DT_FP32 ? (i32)((f32 *)raw)[i]
                            : wrap4(dt, raw[i / 2] >> (4 * (i % 2)));
    CHECK_EQ((u32)got, (u32)want[i]);
  }
  if (dtype_is_packed(dt) && n % 2 != 0) {
    CHECK_EQ(raw[n / 2] >> 4, 0);
  }
}

static void check(Term t, u32 dt, Shape s, i32 const *want) {
  check_ten(thvm_realize(t), dt, s, want);
}

static void test_dtype(u32 dt) {
  Shape flat = {1, {N}}, mat = {2, {5, 7}}, tam = {2, {7, 5}}, row = {1, {5}}, one = {1, {1}};
  i32 a[N], b[N], w[N], f[N];
  for (i32 i = 0; i < N; i++) {
    a[i] = wrap4(dt, 3 * i + 1);
    b[i] = wrap4(dt, 5 * i + 2);
    f[i] = 7 * i - 100;
  }
  Term ta = ten(dt, flat, a), tb = ten(dt, flat, b), tm = ten(dt, mat, a), tf = ten(DT_FP32, flat, f);

  TEST_BEGIN("elementwise");
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] + b[i]);
  check(uop_binary(UOP_ADD, ta, tb), dt, flat, w);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] * b[i]);
  check(uop_binary(UOP_MUL, ta, tb), dt, flat, w);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, -a[i]);
  check(uop_unary(UOP_NEG, ta), dt, flat, w);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] + 9);
  check(uop_binary(UOP_ADD, ta, uop_const(dt, 9)), dt, flat, w);

  TEST_BEGIN("a wrapped value is what a cast and a compare read");
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] + b[i]);
  check(uop_cast(uop_binary(UOP_ADD, ta, tb), DT_FP32), DT_FP32, flat, w);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] + b[i]) < b[i];
  check(uop_cast(uop_binary(UOP_CMPLT, uop_binary(UOP_ADD, ta, tb), tb), DT_FP32), DT_FP32, flat, w);

  TEST_BEGIN("cast");
  check(uop_cast(ta, DT_FP32), DT_FP32, flat, a);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, f[i]);
  check(uop_cast(tf, dt), dt, flat, w);
  check(uop_cast(uop_cast(tf, dt), DT_FP32), DT_FP32, flat, w);
  u32 other = dt == DT_INT4 ? DT_UINT4 : DT_INT4;
  for (u32 i = 0; i < N; i++) w[i] = wrap4(other, a[i]);
  check(uop_cast(ta, other), other, flat, w);
  check(uop_bitcast(ta, other), other, flat, w);

  TEST_BEGIN("movement");
  for (u32 i = 0; i < N; i++) w[i] = a[N - 1 - i];
  check(uop_flip(ta, 1u), dt, flat, w);
  check(uop_reshape(ta, 2, mat.dims), dt, mat, a);
  for (u32 i = 0; i < 7; i++) {
    for (u32 j = 0; j < 5; j++) w[i * 5 + j] = a[j * 7 + i];
  }
  u32 perm[2] = {1, 0}, cut[2] = {3, 8}, pad[2] = {1, 2};
  check(uop_permute(tm, 2, perm), dt, tam, w);
  check(uop_shrink(ta, 1, cut), dt, row, a + 3);
  Shape padded = {1, {8}};
  i32   p[8]   = {0, a[3], a[4], a[5], a[6], a[7], 0, 0};
  check(uop_pad(uop_shrink(ta, 1, cut), 1, pad), dt, padded, p);

  TEST_BEGIN("reduce");
  i32 sum[5] = {0}, max[5], prod = 1;
  for (u32 i = 0; i < 5; i++) {
    max[i] = -16;
    for (u32 j = 0; j < 7; j++) {
      sum[i] = wrap4(dt, sum[i] + a[i * 7 + j]);
      max[i] = a[i * 7 + j] > max[i] ? a[i * 7 + j] : max[i];
    }
  }
  for (u32 i = 0; i < 3; i++) prod = wrap4(dt, prod * a[2 * i]);
  check(uop_reduce(REDUCE_SUM, 1, tm), dt, row, sum);
  check(uop_reduce(REDUCE_MAX, 1, tm), dt, row, max);
  i32   odd[3] = {a[0], a[2], a[4]};
  Shape three  = {1, {3}}, scalar = {0, {0}};
  check(uop_reduce(REDUCE_PROD, 0, ten(dt, three, odd)), dt, scalar, &prod);
  check(ten(dt, one, a), dt, one, a);

  TEST_BEGIN("contiguous, then read");
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, 2 * wrap4(dt, a[i] + b[i]));
  Term s = uop_bufferize_new(uop_binary(UOP_ADD, ta, tb), UOP_SCOPE_GLOBAL, 0, 0, NULL);
  check(uop_binary(UOP_ADD, s, s), dt, flat, w);

  TEST_BEGIN("assign");
  Term dst = ten(dt, flat, b);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, a[i] + b[i]);
  check(uop_binary(UOP_ASSIGN, dst, uop_binary(UOP_ADD, dst, ta)), dt, flat, w);
  check(dst, dt, flat, w);
  for (u32 i = 0; i < N; i++) w[i] = wrap4(dt, w[i] + a[i]);
  check(uop_cast(uop_binary(UOP_ASSIGN, dst, uop_binary(UOP_ADD, dst, ta)), DT_FP32), DT_FP32, flat, w);
  check(dst, dt, flat, w);

  TEST_BEGIN("two roots of one realize");
  i32 v[N];
  for (u32 i = 0; i < N; i++) {
    w[i] = wrap4(dt, a[i] * b[i]);
    v[i] = 2 * w[i];
  }
  Term m       = uop_binary(UOP_MUL, ta, tb);
  Term mf      = uop_cast(m, DT_FP32);
  Term kids[2] = {m, uop_binary(UOP_ADD, mf, mf)};
  Term r       = thvm_realize(term_new_ctr(0, kids, 2));
  CHECK_EQ(term_tag(r), TAG_CTR);
  check_ten(term_ctr_at(r, 0), dt, flat, w);
  check_ten(term_ctr_at(r, 1), DT_FP32, flat, v);

  TEST_BEGIN("the inputs keep their bytes");
  check_ten(ta, dt, flat, a);
  check_ten(tb, dt, flat, b);
}

static CpuBuf const *buf_of(Term t) {
  return &CPU_BUFS[TENS[(u32)term_val(term_resolve(t))].buf_id];
}

// A kernel reads a packed tensor through a u8 alias and its result is an alias
// of the bytes a kernel wrote.  Neither keeps a dropped buffer from a reclaim,
// and a held result keeps its own.
static void test_reclaim(void) {
  TEST_BEGIN("a reclaim frees a dropped packed tensor and keeps a held result");
  Shape s = {1, {N}};
  i32 a[N], w[N];
  for (i32 i = 0; i < N; i++) {
    a[i] = wrap4(DT_INT4, 3 * i + 1);
    w[i] = wrap4(DT_INT4, 2 * a[i]);
  }
  Term in = ten(DT_INT4, s, a), out = 0;
  for (u32 i = 0; i < 3; i++) out = thvm_realize(uop_binary(UOP_ADD, in, in));
  CHECK(buf_of(in)->data != NULL);
  cpu_buf_clear_preserved(1);
  CHECK(mark_gc_preserve_host_roots(&out, 1));
  cpu_buf_pool_free_unpreserved(1);
  cpu_buf_clear_preserved(1);
  CHECK(buf_of(in)->data == NULL);
  check_ten(out, DT_INT4, s, w);
}

int main(void) {
  thvm_init();
  test_dtype(DT_INT4);
  test_dtype(DT_UINT4);
  test_reclaim();
  thvm_free();
  TEST_REPORT();
}
