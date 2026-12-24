// test_sum_parts.c -- a long float32 sum is 16 partial sums (rmu_sums_in_parts in
// src/codegen/render_uop.c), in the compiled CPU kernel and in the walker alike.
//
//   rows     out[r] = sum_x in[r,x], and the same of products of two inputs
//   weights  out[o,c,t] = sum_b sum_x in[b, c, x + t - P] * w[b, o, x], P zeros of
//            padding on each side: a convolution's weight gradient
// Element i of the innermost axis goes to partial sum i % 16; at the end the upper
// half is added to the lower, 8, 4, 2 and 1 at a time.  `Parts` says that in C.
#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"
#include "kernel_harness.h"

#define N_DATA 32768u
static f32 X[N_DATA], W[N_DATA];
static void fill(void) {
  u32 s = 1;
  for (u32 i = 0; i < N_DATA; i++) {
    s = s * 1664525u + 1013904223u;
    X[i] = (f32)(s >> 8) / 16777216.0f - 0.5f;
    s = s * 1664525u + 1013904223u;
    W[i] = (f32)(s >> 8) / 16777216.0f - 0.5f;
  }
}

typedef struct {
  volatile f32 at[16];
} Parts;

static f32 parts_total(Parts *p) {
  for (u32 half = 8; half > 0; half /= 2) {
    for (u32 i = 0; i < half; i++) {
      p->at[i] = p->at[i] + p->at[i + half];
    }
  }
  return p->at[0];
}

static f32 parts_of(f32 const *a, f32 const *b, u32 n) {
  Parts p = {{0}};
  for (u32 i = 0; i < n; i++) {
    volatile f32 v = b != NULL ? a[i] * b[i] : a[i];
    p.at[i % 16]   = p.at[i % 16] + v;
  }
  return parts_total(&p);
}

static f32 one_sum(f32 const *a, f32 const *b, u32 n) {
  volatile f32 sum = 0.0f;
  for (u32 i = 0; i < n; i++) {
    volatile f32 v = b != NULL ? a[i] * b[i] : a[i];
    sum            = sum + v;
  }
  return sum;
}

static Term iadd(Term a, Term b) {
  return uop_int_binary(UOP_IADD, a, b);
}
static Term imul(Term a, u32 k) {
  return uop_int_binary(UOP_IMUL, a, kh_i32((i32)k));
}

static int renders(Term root, char const *text) {
  char  *src = NULL;
  size_t n   = 0;
  FILE  *fp  = open_memstream(&src, &n);
  cg_render_uop_kernel_c_root(root, "k", fp);
  fclose(fp);
  int found = strstr(src, text) != NULL;
  free(src);
  return found;
}

static Term split(Term root, u32 kind, u32 axis, u32 amount) {
  root = uop_dag_apply_kopt(root, (KOpt){ kind, axis, amount });
  CHECK(root != 0);
  return root;
}

static Term rows(KhKernel *k, u32 kind, u32 n_rows, u32 n, int products) {
  kh_init(k, DT_FP32, n_rows);
  Term r  = uop_range(0, KAX_LOOP, n_rows), x = uop_range(1, KAX_REDUCE, n);
  Term at = iadd(imul(r, n), x), el = uop_index_e(kh_input(k, DT_FP32, n_rows * n, X), at);
  if (products) {
    el = uop_binary(UOP_MUL, el, uop_index_e(kh_input(k, DT_FP32, n_rows * n, W), at));
  }
  return uop_store(k->out, r, uop_reduce_ranges(kind, 1, &x, el));
}

static void test_rows(void) {
  static const u32 lengths[] = { 16, 17, 31, 32, 33, 48, 100, 1000 };
  for (u32 i = 0; i < 2 * sizeof lengths / sizeof lengths[0]; i++) {
    u32      n = lengths[i / 2];
    int      products = i % 2;
    f32      want[12];
    KhKernel k;
    for (u32 r = 0; r < 12; r++) {
      want[r] = parts_of(X + r * n, products ? W + r * n : NULL, n);
    }
    Term root = rows(&k, REDUCE_SUM, 12, n, products);
    CHECK(renders(root, "_0[_i] = "));
    kh_check(root, &k, want, "row sums");
    root = split(root, KOP_UPCAST, 0, 4);
    CHECK(renders(root, "_3[_i] = "));
    kh_check(root, &k, want, "four row sums at a time");
  }
}

// One number absorbs every small one that follows it in a running sum.
static void test_small_after_large(void) {
  f32 keep[100];
  memcpy(keep, X, sizeof keep);
  X[0] = 16777216.0f;
  for (u32 i = 1; i < 100; i++) {
    X[i] = 1.0f;
  }
  CHECK(one_sum(X, NULL, 100) == 16777216.0f);
  f32 want = parts_of(X, NULL, 100);
  CHECK(want > 16777216.0f + 90.0f);
  KhKernel k;
  Term     root = rows(&k, REDUCE_SUM, 1, 100, 0);
  kh_check(root, &k, &want, "small after large");
  memcpy(X, keep, sizeof keep);
}

// Short sums, other folds, split reduce axes and gaps keep one running value.
static void test_one_running_value(void) {
  KhKernel k;
  f32      want[12];
  Term     root = rows(&k, REDUCE_SUM, 12, 15, 1);
  for (u32 r = 0; r < 12; r++) {
    want[r] = one_sum(X + r * 15, W + r * 15, 15);
  }
  CHECK(!renders(root, "_part"));
  kh_check(root, &k, want, "short sums");
  root = split(rows(&k, REDUCE_SUM, 12, 64, 1), KOP_UNROLL, 1, 4);
  for (u32 r = 0; r < 12; r++) {
    want[r] = one_sum(X + r * 64, W + r * 64, 64);
  }
  CHECK(!renders(root, "_part"));
  kh_check(root, &k, want, "unrolled sums");
  root = rows(&k, REDUCE_MAX, 12, 100, 0);
  for (u32 r = 0; r < 12; r++) {
    want[r] = X[r * 100];
    for (u32 i = 1; i < 100; i++) {
      want[r] = want[r] < X[r * 100 + i] ? X[r * 100 + i] : want[r];
    }
  }
  CHECK(!renders(root, "_part"));
  kh_check(root, &k, want, "maxima");
  kh_init(&k, DT_FP32, 4);
  Term r  = uop_range(0, KAX_LOOP, 4), x = uop_range(1, KAX_REDUCE, 64);
  Term el = uop_index_e(kh_input(&k, DT_FP32, 256, X), iadd(imul(x, 4), r));
  root    = uop_store(k.out, r, uop_reduce_ranges(REDUCE_SUM, 1, &x, el));
  for (u32 i = 0; i < 4; i++) {
    f32 column[64];
    for (u32 j = 0; j < 64; j++) {
      column[j] = X[4 * j + i];
    }
    want[i] = one_sum(column, NULL, 64);
  }
  CHECK(!renders(root, "_part"));
  kh_check(root, &k, want, "every fourth element");
}

#define OUT_CH  4u
#define IN_CH   4u
#define MAX_OUT (OUT_CH * IN_CH * 5u)
static Term weights(KhKernel *k, u32 batch, u32 n, u32 taps, u32 p) {
  u32 m = n + 2 * p - taps + 1;
  kh_init(k, DT_FP32, OUT_CH * IN_CH * taps);
  Term in = kh_input(k, DT_FP32, batch * IN_CH * n, X), w = kh_input(k, DT_FP32, batch * OUT_CH * m, W);
  Term o  = uop_range(0, KAX_LOOP, OUT_CH), c = uop_range(1, KAX_LOOP, IN_CH), t = uop_range(2, KAX_LOOP, taps);
  Term b  = uop_range(3, KAX_REDUCE, batch), x = uop_range(4, KAX_REDUCE, m);
  Term at = iadd(x, t), ok = 0;
  if (p > 0) {
    ok = uop_int_binary(UOP_IAND, uop_int_binary(UOP_ILT, kh_i32((i32)p - 1), at),
                        uop_int_binary(UOP_ILT, at, kh_i32((i32)(n + p))));
    at = uop_iwhere(ok, iadd(at, kh_i32(-(i32)p)), uop_invalid());
  }
  Term el = uop_index_e(in, iadd(imul(iadd(imul(b, IN_CH), c), n), at));
  if (p > 0) {
    el = uop_iwhere(ok, el, uop_invalid());
  }
  Term g   = uop_index_e(w, iadd(imul(iadd(imul(b, OUT_CH), o), m), x));
  Term sum = uop_reduce_ranges(REDUCE_SUM, 2, (Term[]){ b, x }, uop_binary(UOP_MUL, el, g));
  return uop_store(k->out, iadd(imul(iadd(imul(o, IN_CH), c), taps), t), sum);
}

// The products of padded elements are added with one rounding where the CPU can.
static void weights_expected(f32 *want, u32 batch, u32 n, u32 taps, u32 p) {
  u32 m     = n + 2 * p - taps + 1;
  int fused = p > 0 && cpu_jit_fma();
  for (u32 out = 0; out < OUT_CH * IN_CH * taps; out++) {
    u32   o = out / (IN_CH * taps), c = out / taps % IN_CH, t = out % taps;
    Parts s = {{0}};
    for (u32 b = 0; b < batch; b++) {
      for (u32 x = 0; x < m; x++) {
        int inside     = x + t >= p && x + t < n + p;
        f32 a          = inside ? X[(b * IN_CH + c) * n + x + t - p] : 0.0f;
        f32 g          = W[(b * OUT_CH + o) * m + x];
        volatile f32 v = a * g;
        s.at[x % 16]   = fused ? fmaf(a, g, s.at[x % 16]) : s.at[x % 16] + v;
      }
    }
    want[out] = parts_total(&s);
  }
}

static void test_weight_gradient(void) {
  static const u32 shapes[][4] = { { 5, 32, 3, 1 }, { 5, 24, 5, 0 }, { 3, 64, 3, 0 }, { 2, 19, 3, 1 }, { 4, 40, 5, 2 } };
  for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
    u32 const *s = shapes[i];
    f32        want[MAX_OUT];
    weights_expected(want, s[0], s[1], s[2], s[3]);
    for (u32 axis = 0; axis < 4; axis++) {     // no UPCAST, or of one output axis
      KhKernel k;
      Term     root = weights(&k, s[0], s[1], s[2], s[3]);
      if (axis > 0) {
        root = split(root, KOP_UPCAST, axis - 1, axis == 3 ? s[2] : 4);
      }
      CHECK(renders(root, axis > 0 ? "_2[_i] = " : "_0[_i] = "));
      kh_check(root, &k, want, "weight gradient");
    }
  }
}

// A zero from the padding still multiplies its factor: 0 * inf is NaN.
static void test_infinite_factor_meets_padding(void) {
  f32 keep = W[0], got[MAX_OUT];
  W[0] = INFINITY;
  KhKernel k;
  Term     root = weights(&k, 3, 32, 3, 1);
  CHECK(kh_run_rendered(root, &k, (u8 *)got) && isnan(got[0]) && !isnan(got[2]));
  CHECK(kh_run_walker(root, &k, (u8 *)got) && isnan(got[0]) && !isnan(got[2]));
  W[0] = keep;
}

// Two sums in one value.
static void test_two_sums(void) {
  KhKernel k;
  f32      want[12];
  Term     root = rows(&k, REDUCE_SUM, 12, 50, 0), sum = heap_read(term_val(root) + 2);
  Term     r    = uop_range(0, KAX_LOOP, 12), y = uop_range(2, KAX_REDUCE, 40);
  Term     tail = uop_index_e(k.buf[0], iadd(iadd(imul(r, 50), y), kh_i32(10)));
  Term     two  = uop_reduce_ranges(REDUCE_SUM, 1, &y, tail);
  root = uop_store(k.out, r, uop_binary(UOP_ADD, uop_binary(UOP_MUL, sum, kh_f32(0.25f)), two));
  for (u32 i = 0; i < 12; i++) {
    want[i] = parts_of(X + i * 50, NULL, 50) * 0.25f + parts_of(X + i * 50 + 10, NULL, 40);
  }
  CHECK(renders(root, "_part1_0[") && renders(root, "_part2_0["));
  kh_check(root, &k, want, "two sums");
  kh_check(split(root, KOP_UPCAST, 0, 4), &k, want, "two sums, four at a time");
}

// The largest of sums: the inner one restarts at every step of the outer.
static void test_inside_a_reduce(void) {
  KhKernel k;
  kh_init(&k, DT_FP32, 1);
  Term r   = uop_range(0, KAX_REDUCE, 6), x = uop_range(1, KAX_REDUCE, 40);
  Term el  = uop_index_e(kh_input(&k, DT_FP32, 240, X), iadd(imul(r, 40), x));
  Term top = uop_reduce_ranges(REDUCE_MAX, 1, &r, uop_reduce_ranges(REDUCE_SUM, 1, &x, el));
  f32 want = -INFINITY;
  for (u32 i = 0; i < 6; i++) {
    f32 v = parts_of(X + i * 40, NULL, 40);
    want  = want < v ? v : want;
  }
  Term root = uop_store(k.out, kh_i32(0), top);
  CHECK(renders(root, "_part1_0["));
  kh_check(root, &k, &want, "largest row sum");
}

int main(void) {
  thvm_init();
  fill();
  TEST_BEGIN("sum-parts/rows");
  test_rows();
  TEST_BEGIN("sum-parts/small-after-large");
  test_small_after_large();
  TEST_BEGIN("sum-parts/one-running-value");
  test_one_running_value();
  TEST_BEGIN("sum-parts/weight-gradient");
  test_weight_gradient();
  TEST_BEGIN("sum-parts/infinite-factor-meets-padding");
  test_infinite_factor_meets_padding();
  TEST_BEGIN("sum-parts/two-sums");
  test_two_sums();
  TEST_BEGIN("sum-parts/inside-a-reduce");
  test_inside_a_reduce();
  thvm_free();
  TEST_REPORT();
}
