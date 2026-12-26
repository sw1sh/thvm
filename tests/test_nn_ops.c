// test_nn_ops.c -- src/nn's elementwise, reduce, softmax, norm, select and dot ops
// against host loops, the way a C or FFI caller builds them (no py layer).
//
//   1. nn_elementwise: exp, log, sigmoid, tanh, relu, gelu (both), erf, rsqrt,
//      square, sign, abs, within f32 rounding of libm;
//   2. nn_reduce / nn_mean with keepdim, nn_softmax and its log form; exp of a
//      float16 input in float32, as tinygrad's;
//   3. nn_layernorm and nn_batchnorm with weight and bias;
//   4. nn_maximum / nn_minimum on a broadcast pair with ties, nn_where;
//   5. nn_dot at 2-D, N-D and a vector, nn_linear with a 1-D weight (a multiply);
//   6. shape errors give t == 0, and pow by name;
//   7. tril, triu and causal attention over a symbolic length, at two of its values,
//      and a length no ramp takes, which fails the op;
//   8. nn_gather by both of its forms, its index wider and narrower than int32, and
//      over a symbolic axis;
//   9. nn_scatter by both of its forms: repeated and invalid positions, a mean, the
//      dtype of an int's sum, 64-bit extremes, a symbolic axis.
#include "../src/thvm.c"
#include "test.h"
#include <math.h>

static Tensor leaf(u32 ndim, u32 const *dims, f32 const *data) {
  Shape s = {0};
  s.ndim = ndim;
  memcpy(s.dims, dims, ndim * sizeof dims[0]);
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, (void *)data,
                        (u64)TENS[tid].view.numel * sizeof(f32));
  Tensor t = {term_new(0, TAG_TEN, DT_FP32, tid), DT_FP32, s};
  return t;
}

// Realizes t and compares its n values with want, each within tol * (1 + |want|).
static void check(Tensor t, f32 const *want, u32 n, double tol, char const *what) {
  CHECK(t.t != 0);
  CHECK_EQ(shape_numel(t.shape), n);
  if (t.t == 0) {
    return;
  }
  Term done = term_resolve(thvm_realize(t.t));
  CHECK_EQ(term_tag(done), TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  f32 got[64] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)n * sizeof(f32));
  u32 bad = 0;
  for (u32 i = 0; i < n; i++) {
    if (!(fabs((double)got[i] - want[i]) <= tol * (1.0 + fabs(want[i])))) {
      if (bad++ < 4) {
        fprintf(stderr, "  %s: [%u] got=%.9g want=%.9g\n", what, i, got[i], want[i]);
      }
    }
  }
  CHECK_EQ(bad, 0);
}

// A (cap, w) leaf whose rows are the symbolic length v: its buffer holds all cap.
static Tensor symbolic_leaf(u32 v, u32 cap, u32 w, f32 const *data) {
  u32 const dims[2] = {cap, w};
  Tensor t = leaf(2, dims, data);
  t.shape.dims[0] = kvar_pack_extent(v);
  TENS[term_val(t.t)].view.shape.dims[0] = kvar_pack_extent(v);
  return t;
}

// The n rows of w values a realize of t leaves, rows stride apart.
static void check_rows(Tensor t, f32 const *want, u32 n, u32 w, u32 stride, double tol,
                       char const *what) {
  CHECK(t.t != 0);
  if (t.t == 0) {
    return;
  }
  Term done = term_resolve(thvm_realize(t.t));
  CHECK_EQ(term_tag(done), TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  f32 got[64] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)((n - 1) * stride + w) * sizeof(f32));
  for (u32 r = 0; r < n; r++) {
    for (u32 c = 0; c < w; c++) {
      f32 g = got[r * stride + c], e = want[r * w + c];
      int ok = g == e || fabs((double)g - e) <= tol * (1.0 + fabs(e));
      if (!ok) {
        fprintf(stderr, "  %s: n=%u [%u][%u] got=%.9g want=%.9g\n", what, n, r, c, g, e);
      }
      CHECK(ok);
    }
  }
}

static f32 const xs[6] = {-2.0f, -0.5f, 0.0f, 0.25f, 1.0f, 3.0f};
static u32 const d6[1] = {6}, d23[2] = {2, 3};

static double gelu_tanh(double x) {
  return 0.5 * x * (1.0 + tanh(0.7978845608028654 * (x + 0.044715 * x * x * x)));
}

int main(void) {
  thvm_init();
  f32 want[64];

  TEST_BEGIN("nn/elementwise");
  {
    struct { u32 op; double (*f)(double); double tol; } const ops[] = {
      {NN_EXP, exp, 1e-6},      {NN_SIGMOID, NULL, 1e-6}, {NN_TANH, tanh, 1e-6},
      {NN_GELU, gelu_tanh, 1e-6}, {NN_ERF, erf, 2e-6},    {NN_GELU_ERF, NULL, 2e-6},
      {NN_SQUARE, NULL, 0},     {NN_RELU, NULL, 0},        {NN_SIGN, NULL, 0},
      {NN_ABS, fabs, 0},
    };
    for (u32 k = 0; k < sizeof ops / sizeof ops[0]; k++) {
      for (u32 i = 0; i < 6; i++) {
        double x = xs[i];
        switch (ops[k].op) {
          case NN_SIGMOID:  want[i] = (f32)(1.0 / (1.0 + exp(-x))); break;
          case NN_GELU_ERF: want[i] = (f32)(0.5 * x * (1.0 + erf(x / sqrt(2.0)))); break;
          case NN_SQUARE:   want[i] = (f32)(x * x); break;
          case NN_RELU:     want[i] = (f32)(x > 0 ? x : 0); break;
          case NN_SIGN:     want[i] = (f32)(x > 0 ? 1 : x < 0 ? -1 : 0); break;
          default:          want[i] = (f32)ops[k].f(x); break;
        }
      }
      check(nn_elementwise(ops[k].op, leaf(1, d6, xs)), want, 6, ops[k].tol, "elementwise");
    }
    f32 const pos[3] = {0.25f, 1.0f, 4.0f};
    u32 const d3[1] = {3};
    f32 const logs[3] = {(f32)log(0.25), 0.0f, (f32)log(4.0)}, rs[3] = {2.0f, 1.0f, 0.5f};
    check(nn_elementwise(NN_LOG, leaf(1, d3, pos)), logs, 3, 1e-6, "log");
    check(nn_elementwise(NN_RSQRT, leaf(1, d3, pos)), rs, 3, 1e-6, "rsqrt");
    Tensor bad = nn_elementwise(NN_ELEMENTWISE_COUNT, leaf(1, d3, pos));
    CHECK_EQ(bad.t, 0);
  }

  TEST_BEGIN("nn/reduce-softmax");
  {
    u32 ax1[1] = {1};
    Tensor m = nn_mean(leaf(2, d23, xs), 1, ax1, 1);
    CHECK_EQ(m.shape.ndim, 2);
    CHECK_EQ(m.shape.dims[1], 1);
    f32 const means[2] = {-2.5f / 3, 4.25f / 3};
    check(m, means, 2, 1e-6, "mean keepdim");
    f32 sm[6], lsm[6];
    for (u32 r = 0; r < 2; r++) {
      double mx = -INFINITY, s = 0;
      for (u32 c = 0; c < 3; c++) {
        mx = fmax(mx, xs[r * 3 + c]);
      }
      for (u32 c = 0; c < 3; c++) {
        s += exp(xs[r * 3 + c] - mx);
      }
      for (u32 c = 0; c < 3; c++) {
        sm[r * 3 + c]  = (f32)(exp(xs[r * 3 + c] - mx) / s);
        lsm[r * 3 + c] = (f32)(xs[r * 3 + c] - mx - log(s));
      }
    }
    check(nn_softmax(leaf(2, d23, xs), -1, 0), sm, 6, 1e-6, "softmax");
    check(nn_softmax(leaf(2, d23, xs), 1, 1), lsm, 6, 1e-6, "log_softmax");
  }

  TEST_BEGIN("nn/half-exp-runs-in-float32");
  {
    // exp of a float16 input casts to float32, multiplies by 1/ln 2, takes exp2 and rounds
    // once (tinygrad mixin/elementwise.py:500-501), so each value is exp(x) rounded to half;
    // sigmoid, (1 + (x * (-1/ln 2)).exp2()).reciprocal() (:676), keeps the input's dtype.
    f32 xh[16];
    u16 want16[16];
    for (u32 i = 0; i < 16; i++) {
      xh[i]     = fp16_to_f32(f32_to_fp16(-4.0f + 0.53f * (f32)i));
      want16[i] = f32_to_fp16((f32)exp((double)xh[i]));
    }
    u32 const d16[1] = {16};
    Tensor x = nn_cast(leaf(1, d16, xh), DT_FP16);
    Tensor e = nn_elementwise(NN_EXP, x);
    CHECK_EQ(e.dtype, DT_FP16);
    CHECK_EQ(term_ext(e.t), UOP_CAST);
    CHECK_EQ(term_ext(nn_elementwise(NN_EXP, leaf(1, d16, xh)).t), UOP_EXP2);
    Tensor s = nn_elementwise(NN_SIGMOID, x);
    CHECK_EQ(s.dtype, DT_FP16);
    CHECK_EQ(term_ext(s.t), UOP_RECIP);
    Term done = term_resolve(thvm_realize(e.t));
    CHECK_EQ(term_tag(done), TAG_TEN);
    u16 got16[16] = {0};
    if (term_tag(done) == TAG_TEN) {
      CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got16, sizeof got16);
    }
    u32 bad = 0;
    for (u32 i = 0; i < 16; i++) {
      if (got16[i] != want16[i] && bad++ < 4) {
        fprintf(stderr, "  half exp: [%u] x=%g got=%g want=%g\n", i, xh[i], fp16_to_f32(got16[i]),
                fp16_to_f32(want16[i]));
      }
    }
    CHECK_EQ(bad, 0);
    for (u32 i = 0; i < 6; i++) {
      want[i] = (f32)(1.0 / (1.0 + exp(-(double)xs[i])));
    }
    check(nn_elementwise(NN_SIGMOID, leaf(1, d6, xs)), want, 6, 1e-6, "sigmoid");
  }

  // Ints in float ops, unsigned minimum and subtraction, and sums wider than their operands.
  TEST_BEGIN("nn/dtypes");
  {
    u32 const d4[1] = {4}, ax0[1] = {0};
    f32 const a[4] = {3, 0, 7, 2}, b[4] = {0, 5, 7, 1}, lo[4] = {0, 0, 7, 1};
    f32 const log1[3] = {0, (f32)log(4), (f32)log(100)}, whole[3] = {1, 4, 100}, rs[3] = {1, 0.5f, 0.1f};
    u32 const kinds[4] = {DT_UINT8, DT_INT8, DT_UINT32, DT_INT64}, d3[1] = {3};
    for (u32 i = 0; i < 4; i++) {
      Tensor ia = nn_cast(leaf(1, d4, a), kinds[i]), ib = nn_cast(leaf(1, d4, b), kinds[i]);
      Tensor m  = nn_minimum(ia, ib);
      CHECK_EQ(m.dtype, kinds[i]);
      check(nn_cast(m, DT_FP32), lo, 4, 0, "int minimum");
      f32 diff[4];
      for (u32 k = 0; k < 4; k++) {
        diff[k] = b[k] + 0.5f - a[k];
      }
      check(nn_sub(nn_binop_f(UOP_ADD, leaf(1, d4, b), 0.5), ia), diff, 4, 0, "a float minus an int");
      Tensor w = nn_cast(leaf(1, d3, whole), kinds[i]);
      CHECK_EQ(nn_elementwise(NN_LOG, w).dtype, DT_FP32);
      check(nn_elementwise(NN_LOG, w), log1, 3, 1e-5, "log of an int");
      check(nn_elementwise(NN_RSQRT, w), rs, 3, 1e-6, "rsqrt of an int");
    }
    f32 const big[4] = {30000, 20000, 30000, 40000}, mean[1] = {30000}, hundred[4] = {100, 100, 100, 100};
    Tensor hm = nn_mean(nn_cast(leaf(1, d4, big), DT_FP16), 1, ax0, 0);
    CHECK_EQ(hm.dtype, DT_FP16);
    check(nn_cast(hm, DT_FP32), mean, 1, 0, "a half mean whose sum is past fp16");
    u32 const d1122[4] = {1, 1, 2, 2}, one[2] = {1, 1};
    i32 const pad[4] = {0};
    f32 const sum[1] = {40000};
    Tensor ix = nn_cast(leaf(4, d1122, hundred), DT_INT8), none = {0};
    Tensor c  = nn_conv2d(ix, ix, none, 1, one, one, pad);
    CHECK_EQ(c.dtype, DT_INT32);
    check(nn_cast(c, DT_FP32), sum, 1, 0, "an int8 convolution sums in int32");
  }

  TEST_BEGIN("nn/norms");
  {
    u32 ax1[1] = {1};
    f32 ln[6], bn[6];
    for (u32 r = 0; r < 2; r++) {
      double mu = 0, var = 0;
      for (u32 c = 0; c < 3; c++) {
        mu += xs[r * 3 + c] / 3.0;
      }
      for (u32 c = 0; c < 3; c++) {
        var += (xs[r * 3 + c] - mu) * (xs[r * 3 + c] - mu) / 3.0;
      }
      for (u32 c = 0; c < 3; c++) {
        ln[r * 3 + c] = (f32)((xs[r * 3 + c] - mu) / sqrt(var + 1e-5));
      }
    }
    check(nn_layernorm(leaf(2, d23, xs), 1, ax1, 1e-5), ln, 6, 1e-5, "layernorm");
    f32 const mean[3] = {0.5f, -1.0f, 2.0f}, inv[3] = {2.0f, 0.5f, 1.0f};
    f32 const wt[3] = {1.5f, -1.0f, 0.25f}, bs[3] = {0.0f, 1.0f, -2.0f};
    u32 const d3[1] = {3};
    for (u32 i = 0; i < 6; i++) {
      u32 c = i % 3;
      bn[i] = (xs[i] - mean[c]) * inv[c] * wt[c] + bs[c];
    }
    check(nn_batchnorm(leaf(2, d23, xs), leaf(1, d3, wt), leaf(1, d3, bs), leaf(1, d3, mean),
                       leaf(1, d3, inv), 1, ax1), bn, 6, 0, "batchnorm");
  }

  TEST_BEGIN("nn/select");
  {
    f32 const row[3] = {0.0f, 1.0f, 5.0f};   // xs[4] == row[1]: a tie
    u32 const d3[1] = {3};
    f32 mx[6], mn[6], wh[6];
    for (u32 i = 0; i < 6; i++) {
      mx[i] = xs[i] > row[i % 3] ? xs[i] : row[i % 3];
      mn[i] = xs[i] < row[i % 3] ? xs[i] : row[i % 3];
      wh[i] = row[i % 3] != 0 ? xs[i] : -xs[i];
    }
    check(nn_maximum(leaf(2, d23, xs), leaf(1, d3, row)), mx, 6, 0, "maximum");
    check(nn_minimum(leaf(2, d23, xs), leaf(1, d3, row)), mn, 6, 0, "minimum");
    Tensor x = leaf(2, d23, xs);
    check(nn_where(leaf(1, d3, row), x, nn_unary(UOP_NEG, x)), wh, 6, 0, "where");
    u32 const d2[1] = {2};
    Tensor bad = nn_maximum(leaf(2, d23, xs), leaf(1, d2, row));
    CHECK_EQ(bad.t, 0);
  }

  TEST_BEGIN("nn/dot");
  {
    f32 w[12];
    for (u32 i = 0; i < 12; i++) {
      w[i] = (f32)((i32)(i % 5) - 2) * 0.5f;
    }
    u32 const d34[2] = {3, 4}, d223[3] = {2, 2, 3}, d3[1] = {3};
    f32 xx[12];
    for (u32 i = 0; i < 12; i++) {
      xx[i] = (f32)((i32)(i * 7 % 9) - 4) * 0.25f;
    }
    // (2, 3) @ (3, 4) and (2, 2, 3) @ (3, 4), batch rows of xx.
    for (u32 r = 0; r < 4; r++) {
      for (u32 c = 0; c < 4; c++) {
        f32 acc = 0;
        for (u32 k = 0; k < 3; k++) {
          acc += xx[r * 3 + k] * w[k * 4 + c];
        }
        want[r * 4 + c] = acc;
      }
    }
    check(nn_dot(leaf(2, d23, xx), leaf(2, d34, w)), want, 8, 0, "dot 2-D");
    Tensor nd = nn_dot(leaf(3, d223, xx), leaf(2, d34, w));
    CHECK_EQ(nd.shape.ndim, 3);
    check(nd, want, 16, 0, "dot N-D");
    check(nn_dot(leaf(1, d3, xx), leaf(2, d34, w)), want, 4, 0, "dot vector");
    f32 const wv[3] = {2.0f, -1.0f, 0.5f};
    f32 mul[6];
    for (u32 i = 0; i < 6; i++) {
      mul[i] = xx[i] * wv[i % 3];
    }
    Tensor none = {0};
    check(nn_linear(leaf(2, d23, xx), leaf(1, d3, wv), none), mul, 6, 0, "linear 1-D");
    Tensor bad = nn_dot(leaf(2, d23, xx), leaf(2, d23, xx));
    CHECK_EQ(bad.t, 0);
  }

  TEST_BEGIN("nn/tri-attention-loss-pool");
  {
    // tril / triu of (2, 3).
    f32 lo[6], up[6];
    for (u32 i = 0; i < 6; i++) {
      u32 r = i / 3, c = i % 3;
      lo[i] = c <= r ? xs[i] : 0.0f;
      up[i] = c >= r ? xs[i] : 0.0f;
    }
    check(nn_tri(leaf(2, d23, xs), 0, 1), lo, 6, 0, "tril");
    check(nn_tri(leaf(2, d23, xs), 0, 0), up, 6, 0, "triu");
    // Causal attention, q = k = v = xs as (2, 3): row i attends to rows <= i.
    f32 att[6];
    for (u32 i = 0; i < 2; i++) {
      double s[2], m = -INFINITY, z = 0;
      for (u32 j = 0; j <= i; j++) {
        s[j] = 0;
        for (u32 c = 0; c < 3; c++) {
          s[j] += (double)xs[i * 3 + c] * xs[j * 3 + c] / sqrt(3.0);
        }
        m = fmax(m, s[j]);
      }
      for (u32 j = 0; j <= i; j++) {
        z += exp(s[j] - m);
      }
      for (u32 c = 0; c < 3; c++) {
        double a = 0;
        for (u32 j = 0; j <= i; j++) {
          a += exp(s[j] - m) / z * xs[j * 3 + c];
        }
        att[i * 3 + c] = (f32)a;
      }
    }
    Tensor none = {0};
    check(nn_scaled_dot_product_attention(leaf(2, d23, xs), leaf(2, d23, xs), leaf(2, d23, xs),
                                          none, 1), att, 6, 1e-5, "causal attention");
    // A bool mask hides the keys where it is false.
    u8 const seen[4] = {1, 0, 1, 1};
    u32 seen_tid = tensor_alloc(&CPU_BACKEND, (Shape){2, {2, 2}}, DT_BOOL);
    CPU_BACKEND.buf_write(TENS[seen_tid].buf_id, seen, sizeof seen);
    Tensor lower = {term_new(0, TAG_TEN, DT_BOOL, seen_tid), DT_BOOL, {2, {2, 2}}};
    check(nn_scaled_dot_product_attention(leaf(2, d23, xs), leaf(2, d23, xs), leaf(2, d23, xs),
                                          lower, 0), att, 6, 1e-5, "attention under a bool mask");
    // The same over a symbolic number of tokens, up to 5 of width 2, at two of its values.
    f32 toks[10];
    for (u32 i = 0; i < 10; i++) {
      toks[i] = (f32)((i * 7) % 10) / 4.0f - 1.0f;
    }
    u32 v = kvar_alloc("n", 1, 5), rows = kvar_pack_extent(v);
    for (u32 n = 4; n >= 2; n -= 2) {
      kvar_set_runtime(v, n);
      f32 low[25] = {0}, upp[25] = {0}, want[10];
      for (u32 r = 0; r < n; r++) {
        for (u32 c = 0; c < n; c++) {
          low[r * n + c] = c <= r ? 3.0f : 0.0f;
          upp[r * n + c] = c > r ? -INFINITY : 0.0f;
        }
        double s[5], z = 0, a[2] = {0, 0};
        for (u32 j = 0; j <= r; j++) {
          s[j] = exp(((double)toks[2 * r] * toks[2 * j] + (double)toks[2 * r + 1] * toks[2 * j + 1])
                     / sqrt(2.0));
          z += s[j];
        }
        for (u32 j = 0; j <= r; j++) {
          a[0] += s[j] / z * toks[2 * j];
          a[1] += s[j] / z * toks[2 * j + 1];
        }
        want[2 * r]     = (f32)a[0];
        want[2 * r + 1] = (f32)a[1];
      }
      Shape sym = {2, {rows, rows}};
      check_rows(nn_tri(nn_full(3.0, DT_FP32, sym), 0, 1), low, n, n, 5, 0, "symbolic tril");
      check_rows(nn_tri(nn_full(-INFINITY, DT_FP32, sym), 1, 0), upp, n, n, 5, 0, "symbolic triu");
      Tensor x = symbolic_leaf(v, 5, 2, toks);
      check_rows(nn_scaled_dot_product_attention(x, x, x, none, 1), want, n, 2, 2, 1e-5,
                 "symbolic causal attention");
    }
    // A length past the longest ramp fails tril, and causal attention does not go unmasked.
    u32 const far = KVAR_BASE - 1;
    CHECK_EQ(nn_tri(nn_full(1.0, DT_FP32, (Shape){2, {1, far}}), 0, 1).t, 0);
    Tensor q1 = nn_full(1.0, DT_FP32, (Shape){2, {1, 1}}), kf = nn_full(1.0, DT_FP32, (Shape){2, {far, 1}});
    CHECK_EQ(nn_scaled_dot_product_attention(q1, kf, kf, none, 1).t, 0);
    CHECK(nn_scaled_dot_product_attention(q1, kf, kf, none, 0).t != 0);
    // Sparse cross-entropy of (2, 3) logits at labels {2, 0}.
    u32 lab_tid = tensor_alloc(&CPU_BACKEND, (Shape){1, {2}}, DT_INT32);
    i32 const labels[2] = {2, 0};
    CPU_BACKEND.buf_write(TENS[lab_tid].buf_id, (void *)labels, sizeof labels);
    Tensor y = {term_new(0, TAG_TEN, DT_INT32, lab_tid), DT_INT32, {1, {2}}};
    double nll = 0;
    for (u32 r = 0; r < 2; r++) {
      double mx = fmax(fmax(xs[r * 3], xs[r * 3 + 1]), xs[r * 3 + 2]), z = 0;
      for (u32 c = 0; c < 3; c++) {
        z += exp(xs[r * 3 + c] - mx);
      }
      nll -= (xs[r * 3 + (u32)labels[r]] - mx - log(z)) / 2.0;
    }
    f32 const ce[1] = {(f32)nll};
    check(nn_sparse_categorical_crossentropy(leaf(2, d23, xs), y, -1), ce, 1, 1e-6, "sparse ce");
    // Labels {-1, 0}: the mean is over the second row alone.
    u32 pad_tid = tensor_alloc(&CPU_BACKEND, (Shape){1, {2}}, DT_INT32);
    i32 const padded[2] = {-1, 0};
    CPU_BACKEND.buf_write(TENS[pad_tid].buf_id, (void *)padded, sizeof padded);
    Tensor yp = {term_new(0, TAG_TEN, DT_INT32, pad_tid), DT_INT32, {1, {2}}};
    double mx = fmax(fmax(xs[3], xs[4]), xs[5]), z = 0;
    for (u32 c = 0; c < 3; c++) {
      z += exp(xs[3 + c] - mx);
    }
    f32 const kept[1] = {(f32)(log(z) + mx - xs[3])};
    check(nn_sparse_categorical_crossentropy(leaf(2, d23, xs), yp, -1), kept, 1, 1e-6, "sparse ce, a label of -1");
    // max_pool2d of (1, 4, 4): 2x2 tiles (the reshape path) and 3x3 stride 1 (the unfold).
    f32 img[16];
    for (u32 i = 0; i < 16; i++) {
      img[i] = (f32)((i * 5) % 16);
    }
    u32 const d144[3] = {1, 4, 4}, k2[2] = {2, 2}, k3[2] = {3, 3}, one[2] = {1, 1};
    f32 p2[4], p3[4];
    for (u32 oh = 0; oh < 2; oh++) {
      for (u32 ow = 0; ow < 2; ow++) {
        f32 a = -INFINITY, b = -INFINITY;
        for (u32 kh = 0; kh < 3; kh++) {
          for (u32 kw = 0; kw < 3; kw++) {
            if (kh < 2 && kw < 2) {
              a = fmaxf(a, img[(oh * 2 + kh) * 4 + ow * 2 + kw]);
            }
            b = fmaxf(b, img[(oh + kh) * 4 + ow + kw]);
          }
        }
        p2[oh * 2 + ow] = a;
        p3[oh * 2 + ow] = b;
      }
    }
    check(nn_max_pool2d(leaf(3, d144, img), 2, k2, k2, one), p2, 4, 0, "max_pool2d tiles");
    check(nn_max_pool2d(leaf(3, d144, img), 2, k3, one, one), p3, 4, 0, "max_pool2d unfold");
  }

  TEST_BEGIN("nn/gather");
  {
    // Row r of xs as (2, 3) at 2 indices, and rows of it along axis 0, one index out of
    // range each way.  An int64 index past int32 must not wrap back into the axis.
    u32 const d22[2] = {2, 2}, d13[2] = {1, 3}, d32[2] = {3, 2};
    f32 const col[4] = {2, 0, -1, 1}, row[3] = {1, 0, 2}, far[4] = {4294967296.0f, 0, 2, 1};
    f32 const at_col[4] = {xs[2], xs[0], 0, xs[4]}, at_row[3] = {xs[3], xs[1], 0};
    f32 const at_far[4] = {0, xs[0], xs[5], xs[4]};
    for (u32 native = 0; native < 2; native++) {
      Tensor (*g)(Tensor, Tensor, u32) = native ? nn_gather : nn_gather_one_hot;
      Tensor x = leaf(2, d23, xs);
      check(g(x, nn_cast(leaf(2, d22, col), DT_INT32), 1), at_col, 4, 0, "gather, axis 1");
      check(g(x, nn_cast(leaf(2, d13, row), DT_UINT8), 0), at_row, 3, 0, "gather, axis 0, uint8");
      check(g(x, nn_cast(leaf(2, d22, far), DT_INT64), 1), at_far, 4, 0, "gather, int64");
      Tensor ints = g(nn_cast(x, DT_INT8), nn_cast(leaf(2, d22, col), DT_INT32), 1);
      CHECK_EQ(ints.dtype, DT_INT8);
      CHECK_EQ(ints.shape.dims[1], 2);
    }
    CHECK_EQ(term_ext(nn_gather(leaf(2, d23, xs), nn_cast(leaf(2, d22, col), DT_INT32), 1).t), UOP_GATHER);
    // A float index, more rows than x has, another rank.
    CHECK_EQ(nn_gather(leaf(2, d23, xs), leaf(2, d22, col), 1).t, 0);
    CHECK_EQ(nn_gather(leaf(2, d23, xs), nn_cast(leaf(2, d32, xs), DT_INT32), 1).t, 0);
    CHECK_EQ(nn_gather(leaf(2, d23, xs), nn_cast(leaf(1, (u32[1]){2}, col), DT_INT32), 1).t, 0);
    // Rows of a table with a symbolic number of them: past its current value reads 0.
    f32 table[10];
    for (u32 i = 0; i < 10; i++) {
      table[i] = (f32)i + 1;
    }
    u32 v = kvar_alloc("rows", 1, 5);
    f32 const ids[4] = {1, 3, 4, 0};
    for (u32 n = 4; n >= 2; n -= 2) {
      kvar_set_runtime(v, n);
      f32 want[4];
      for (u32 i = 0; i < 4; i++) {
        want[i] = ids[i] < (f32)n ? table[2 * (u32)ids[i] + i % 2] : 0;
      }
      check(nn_gather(symbolic_leaf(v, 5, 2, table), nn_cast(leaf(2, d22, ids), DT_INT32), 0),
            want, 4, 0, "gather, symbolic axis");
    }
  }

  TEST_BEGIN("nn/scatter");
  {
    // Position 1 is written twice and 7 is outside; src has a row more than the index.
    f32 const base[4] = {10, 20, 30, 25}, src[5] = {1, 2, 3, 4, 99}, at[4] = {1, 7, 1, 3};
    static struct { u32 kind, self; f32 want[4]; } const cases[11] = {
      {SCATTER_SUM, 1, {10, 24, 30, 29}},     {SCATTER_SUM, 0, {10, 4, 30, 4}},
      {SCATTER_PROD, 1, {10, 60, 30, 100}},   {SCATTER_PROD, 0, {10, 3, 30, 4}},
      {SCATTER_MAX, 1, {10, 20, 30, 25}},     {SCATTER_MAX, 0, {10, 3, 30, 4}},
      {SCATTER_MIN, 1, {10, 1, 30, 4}},       {SCATTER_MIN, 0, {10, 1, 30, 4}},
      {NN_SCATTER_MEAN, 1, {10, 8, 30, 14.5f}}, {NN_SCATTER_MEAN, 0, {10, 2, 30, 4}},
      {SCATTER_REPLACE, 1, {10, 3, 30, 4}},
    };
    static u32 const kinds_of[5] = {DT_FP32, DT_FP16, DT_INT64, DT_UINT8, DT_INT8};
    Tensor idx = nn_cast(leaf(1, (u32[1]){4}, at), DT_INT32);
    for (u32 d = 0; d < 5; d++) {
      u32 dt = kinds_of[d];
      Tensor x = nn_cast(leaf(1, (u32[1]){4}, base), dt), s = nn_cast(leaf(1, (u32[1]){5}, src), dt);
      Tensor cut = nn_shrink_to(s, (u32[1]){4});
      for (u32 c = 0; c < 11; c++) {
        char what[48];
        snprintf(what, sizeof what, "scatter kind %u self %u dtype %u", cases[c].kind, cases[c].self, dt);
        Tensor y = nn_scatter(x, idx, s, 0, cases[c].kind, (int)cases[c].self);
        check(nn_cast(y, DT_FP32), cases[c].want, 4, 1e-6, what);
        if (cases[c].kind != NN_SCATTER_MEAN) {
          check(nn_cast(nn_scatter_one_hot(x, idx, cut, 0, cases[c].kind, (int)cases[c].self), DT_FP32),
                cases[c].want, 4, 1e-6, what);
        }
      }
      CHECK_EQ(nn_scatter(x, idx, s, 0, SCATTER_SUM, 1).dtype,
               d < 2 ? dt : dt == DT_INT64 ? DT_INT64 : dt == DT_UINT8 ? DT_UINT32 : DT_INT32);
      CHECK_EQ(nn_scatter(x, idx, s, 0, NN_SCATTER_MEAN, 1).dtype, d < 2 ? dt : DT_FP32);
      CHECK_EQ(nn_scatter(x, idx, s, 0, SCATTER_MAX, 1).dtype, dt);
    }
    // An f64 mean divides in f64: 1 / 3 in f32 is 1e-8 off.
    Tensor third = nn_scatter(nn_cast(leaf(1, (u32[1]){4}, (f32[4]){0, 5, 0, 0}), DT_FP64), idx,
                              nn_cast(leaf(1, (u32[1]){5}, (f32[5]){1, 0, 1, 0, 0}), DT_FP64), 0, NN_SCATTER_MEAN, 1);
    Tensor off   = nn_binop(UOP_ADD, third, nn_full(-7.0 / 3.0, DT_FP64, third.shape));
    check(nn_cast(nn_binop_f(UOP_MUL, off, 1e12), DT_FP32), (f32[4]){-7e12f / 3, 0, -7e12f / 3, -7e12f / 3}, 4,
          1e-3, "f64 mean");
    // A bool's last write, false after true.
    Tensor flags = nn_cast(leaf(1, (u32[1]){4}, (f32[4]){1, 0, 0, 1}), DT_BOOL);
    Tensor put   = nn_cast(leaf(1, (u32[1]){4}, (f32[4]){1, 1, 0, 0}), DT_BOOL);
    f32 const kept[4] = {1, 0, 0, 0};
    check(nn_cast(nn_scatter(flags, idx, put, 0, SCATTER_REPLACE, 1), DT_FP32), kept, 4, 0, "bool");
    check(nn_cast(nn_scatter_one_hot(flags, idx, put, 0, SCATTER_REPLACE, 1), DT_FP32), kept, 4, 0,
          "bool, one-hot");
    // Another dtype, a float index, a src shorter than the index, a kind there is not.
    Tensor x = leaf(1, (u32[1]){4}, base), s = leaf(1, (u32[1]){5}, src);
    CHECK_EQ(nn_scatter(nn_cast(x, DT_INT32), idx, s, 0, SCATTER_SUM, 1).t, 0);
    CHECK_EQ(nn_scatter(x, leaf(1, (u32[1]){4}, at), s, 0, SCATTER_SUM, 1).t, 0);
    CHECK_EQ(nn_scatter(x, idx, leaf(1, (u32[1]){3}, src), 0, SCATTER_SUM, 1).t, 0);
    CHECK_EQ(nn_scatter(x, idx, s, 0, NN_SCATTER_MEAN + 1, 1).t, 0);
    // Rows into a table with a symbolic number of them: past its current value they are dropped.
    f32 table[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    u32 v = kvar_alloc("scatter_rows", 1, 5);
    f32 const ids[4] = {1, 1, 3, 3}, put2[4] = {50, 51, 70, 71};
    for (u32 n = 4; n >= 2; n -= 2) {
      kvar_set_runtime(v, n);
      f32 want[8];
      for (u32 i = 0; i < 2 * n; i++) {
        want[i] = i / 2 == 1 ? put2[i - 2] : i / 2 == 3 ? put2[i - 4] : table[i];
      }
      Tensor rows = nn_cast(leaf(2, (u32[2]){2, 2}, ids), DT_INT32);
      check_rows(nn_scatter(symbolic_leaf(v, 5, 2, table), rows, leaf(2, (u32[2]){2, 2}, put2), 0,
                            SCATTER_REPLACE, 1), want, n, 2, 2, 0, "scatter, symbolic axis");
    }
  }

  TEST_BEGIN("nn/call");
  {
    Tensor x = leaf(2, d23, xs);
    i32 const sm[2] = {-1, 0}, pad_short[3] = {UOP_PAD, 1, 1}, perm_dup[3] = {UOP_PERMUTE, 0, 0};
    i32 const bad_axis[2] = {2, 0}, conv_short[3] = {1, 1, 1};
    Tensor r = nn_call(NN_OP_SOFTMAX, &x, 1, sm, 2, NULL, 0);
    CHECK(r.t != 0);
    CHECK_EQ(r.shape.ndim, 2);
    CHECK_EQ(nn_call(NN_OP_COUNT + NN_ELEMENTWISE_COUNT, &x, 1, sm, 2, NULL, 0).t, 0);
    CHECK_EQ(nn_call(NN_OP_MOVE, &x, 1, pad_short, 3, NULL, 0).t, 0);
    CHECK_EQ(nn_call(NN_OP_MOVE, &x, 1, perm_dup, 3, NULL, 0).t, 0);
    CHECK_EQ(nn_call(NN_OP_SOFTMAX, &x, 1, bad_axis, 2, NULL, 0).t, 0);
    CHECK_EQ(nn_call(NN_OP_DOT, &x, 1, NULL, 0, NULL, 0).t, 0);
    // DOT's int is 1 + the dtype to sum in; 0 is none.
    Tensor xx[2] = {x, leaf(2, (u32[2]){3, 2}, xs)};
    CHECK_EQ(nn_call(NN_OP_DOT, xx, 2, (i32[1]){0}, 1, NULL, 0).dtype, DT_FP32);
    CHECK_EQ(nn_call(NN_OP_DOT, xx, 2, (i32[1]){1 + DT_FP64}, 1, NULL, 0).dtype, DT_FP64);
    CHECK_EQ(nn_call(NN_OP_DOT, xx, 2, (i32[1]){1 + DT_COUNT}, 1, NULL, 0).t, 0);
    Tensor xw[3] = {leaf(4, (u32[4]){1, 1, 3, 3}, xs), leaf(4, (u32[4]){1, 1, 2, 2}, xs), {0}};
    CHECK_EQ(nn_call(NN_OP_CONV2D, xw, 3, conv_short, 3, NULL, 0).t, 0);
    CHECK_EQ(nn_op_id("conv_transpose2d"), NN_OP_CONV_TRANSPOSE2D);
    // tinygrad's least_upper_dtype.
    CHECK_EQ(nn_promote(DT_FP32, DT_FP64), DT_FP64);
    CHECK_EQ(nn_promote(DT_INT32, DT_FP32), DT_FP32);
    CHECK_EQ(nn_promote(DT_INT32, DT_FP16), DT_FP16);
    CHECK_EQ(nn_promote(DT_FP16, DT_BF16), DT_FP32);
    CHECK_EQ(nn_promote(DT_UINT8, DT_INT8), DT_INT16);
    CHECK_EQ(nn_promote(DT_BOOL, DT_INT32), DT_INT32);
    CHECK_EQ(nn_promote(DT_INT64, DT_UINT64), DT_FP32);
    CHECK_EQ(nn_op_id("nope"), UINT32_MAX);
    i32 const none_i[1] = {0};
    check(nn_call(nn_op_id("square"), &x, 1, none_i, 0, NULL, 0),
          (f32[6]){4.0f, 0.25f, 0.0f, 0.0625f, 1.0f, 9.0f}, 6, 0, "square by name");
    // tinygrad's pow: a negative base takes an integer exponent's sign, a fractional one is nan,
    // 0 ** 0 is 1.
    f32 const be[2][5] = {{2.0f, -2.0f, -2.0f, 0.0f, 9.0f}, {3.0f, 3.0f, 0.5f, 0.0f, 0.5f}};
    Tensor bx[2] = {leaf(1, (u32[1]){5}, be[0]), leaf(1, (u32[1]){5}, be[1])};
    Tensor pw = nn_call(nn_op_id("pow"), bx, 2, NULL, 0, NULL, 0);
    CHECK(pw.t != 0);
    if (pw.t != 0) {
      f32 got[5] = {0};
      Term done = term_resolve(thvm_realize(pw.t));
      CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
      CHECK(fabsf(got[0] - 8.0f) < 1e-5f && fabsf(got[1] + 8.0f) < 1e-5f && isnan(got[2]));
      CHECK(got[3] == 1.0f && fabsf(got[4] - 3.0f) < 1e-5f);
    }
    // An int pair: a negative exponent truncates to 0 but for a base of +-1 (xpow_int).
    i32 const ib[5] = {0, 1, -1, 2, -1}, ie[5] = {-1, -5, -5, -1, -6};
    Tensor ix[2];
    for (u32 k = 0; k < 2; k++) {
      u32 tid = tensor_alloc(&CPU_BACKEND, (Shape){1, {5}}, DT_INT32);
      CPU_BACKEND.buf_write(TENS[tid].buf_id, (void *)(k ? ie : ib), sizeof ib);
      ix[k] = (Tensor){term_new(0, TAG_TEN, DT_INT32, tid), DT_INT32, {1, {5}}};
    }
    Tensor ip = nn_call(nn_op_id("pow"), ix, 2, NULL, 0, NULL, 0);
    CHECK(ip.t != 0 && ip.dtype == DT_INT32);
    if (ip.t != 0) {
      i32 got[5] = {0};
      Term done = term_resolve(thvm_realize(ip.t));
      CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
      CHECK(got[0] == 0 && got[1] == 1 && got[2] == -1 && got[3] == 0 && got[4] == 1);
    }
    // A constant exponent is tinygrad's simplify_pow: an int x ** 7 by squaring, exact
    // where exp2(7 log2 x) in f32 reads 19487160 for 11 ** 7.
    i32 const sb[3] = {11, 12, 13};
    u32 stid = tensor_alloc(&CPU_BACKEND, (Shape){1, {3}}, DT_INT32);
    CPU_BACKEND.buf_write(TENS[stid].buf_id, (void *)sb, sizeof sb);
    Tensor sp[2] = {{term_new(0, TAG_TEN, DT_INT32, stid), DT_INT32, {1, {3}}},
                    nn_full(7.0, DT_INT32, (Shape){0, {0}})};
    Tensor p7 = nn_call(nn_op_id("pow"), sp, 2, NULL, 0, NULL, 0);
    CHECK(p7.t != 0 && p7.dtype == DT_INT32);
    if (p7.t != 0) {
      i32 got[3] = {0};
      Term done = term_resolve(thvm_realize(p7.t));
      CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
      CHECK(got[0] == 19487171 && got[1] == 35831808 && got[2] == 62748517);
    }
  }

  TEST_REPORT();
}
