// test_realize_decisions.c -- which values get a buffer, tinygrad's
// run_rangeify (schedule/indexing.py:245-276) and remove_bufferize
// (schedule/rangeify.py:46-102).
//
// Each case counts the kernels one realize schedules, checks the size of the
// buffers they write, and compares the values byte for byte with a host
// reference.  Small integers keep every sum exact.
#include "../src/thvm.c"
#include "test.h"

#define N 4
#define D 6

static f32 A[N * D], B[N * D], C[N * D], E[N * D];

static Term leaf(u32 ndim, u32 d0, u32 d1, f32 const *data) {
  Shape s = {0};
  s.ndim    = ndim;
  s.dims[0] = d0;
  s.dims[1] = d1;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, (void *)data,
                        (u64)TENS[tid].view.numel * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term vec(f32 const *data)  { return leaf(1, D, 0, data); }
static Term mat(f32 const *data)  { return leaf(2, N, D, data); }
static Term add(Term a, Term b)   { return uop_binary(UOP_ADD, a, b); }
static Term mul(Term a, Term b)   { return uop_binary(UOP_MUL, a, b); }

// t[0:n] padded back to D elements.
static Term head(Term t, u32 n) {
  u32 cut[2] = { 0, n };
  u32 pad[2] = { 0, D - n };
  return uop_pad(uop_shrink(t, 1, cut), 1, pad);
}

static Term broadcast_row(Term t) {
  u32 r[2] = { 1, D };
  u32 e[2] = { N, D };
  return uop_expand(uop_reshape(t, 2, r), 2, e);
}

// Realizes `root`: the kernels scheduled, and the largest buffer any but the last
// one writes, in elements.
typedef struct {
  u32 kernels;
  u32 inner_numel;
} Run;

static Run run(Term root, f32 const *want, u32 n) {
  Run  r    = { 0, 0 };
  u32  k0   = KERNELS_NEXT;
  Term done = term_resolve(thvm_realize(root));
  r.kernels = KERNELS_NEXT - k0;
  for (u32 k = k0; k + 1 < KERNELS_NEXT; k++) {
    if (KERNELS[k].output_numel > r.inner_numel) {
      r.inner_numel = KERNELS[k].output_numel;
    }
  }
  CHECK_EQ(term_tag(done), TAG_TEN);
  f32 got[64] = { 0 };
  if (term_tag(done) == TAG_TEN) {
    CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)n * sizeof(f32));
  }
  for (u32 i = 0; i < n; i++) {
    if (got[i] != want[i]) {
      fprintf(stderr, "  out[%u] got %g want %g\n", i, got[i], want[i]);
      CHECK(got[i] == want[i]);
      break;
    }
  }
  return r;
}

int main(void) {
  thvm_init();
  for (u32 i = 0; i < N * D; i++) {
    A[i] = (f32)i;
    B[i] = (f32)(3 * i) - 7.0f;
    C[i] = 11.0f - (f32)i;
    E[i] = (f32)(i % 5);
  }
  f32 want[64];

  // Both readers index the product at the output's own range and differ only in
  // where that range is valid, so its value is shared, valid where either is
  // (indexing.py:250-261).
  TEST_BEGIN("realize-decisions/ranges-that-differ-in-valid-are-shared");
  {
    Term p = mul(vec(A), vec(B));
    for (u32 i = 0; i < D; i++) {
      want[i] = (i < 2 ? A[i] * B[i] : 0.0f) + (i < 5 ? A[i] * B[i] : 0.0f);
    }
    CHECK_EQ(run(add(head(p, 2), head(p, 5)), want, D).kernels, 1);
  }

  // One reader is valid everywhere, so the value is too.
  TEST_BEGIN("realize-decisions/a-reader-valid-everywhere");
  {
    Term p = mul(vec(A), vec(B));
    for (u32 i = 0; i < D; i++) {
      want[i] = (i < 2 ? A[i] * B[i] : 0.0f) + A[i] * B[i];
    }
    CHECK_EQ(run(add(head(p, 2), p), want, D).kernels, 1);
  }

  // Readers at different indices realize the value; it reads two buffers and no
  // reduce, so each reader computes it instead, a view of it included.
  TEST_BEGIN("realize-decisions/a-cheap-value-is-recomputed");
  {
    Term p = mul(vec(A), vec(B));
    for (u32 i = 0; i < D; i++) {
      want[i] = A[i] * B[i] + A[D - 1 - i] * B[D - 1 - i];
    }
    CHECK_EQ(run(add(p, uop_flip(p, 1)), want, D).kernels, 1);
    u32  two[2] = { 2, D / 2 };
    u32  swap[2] = { 1, 0 };
    Term v = uop_reshape(mul(vec(A), vec(B)), 2, two);
    Term w = uop_reshape(uop_permute(v, 2, swap), 2, two);
    for (u32 i = 0; i < D; i++) {
      u32 j = (i % 2) * (D / 2) + i / 2;
      want[i] = A[i] * B[i] + A[j] * B[j];
    }
    CHECK_EQ(run(add(v, w), want, D).kernels, 1);
  }

  // Four buffers are too many to read again (rangeify.py:85).
  TEST_BEGIN("realize-decisions/four-buffers-are-kept");
  {
    Term s = add(add(add(vec(A), vec(B)), vec(C)), vec(E));
    for (u32 i = 0; i < D; i++) {
      u32 j = D - 1 - i;
      want[i] = A[i] + B[i] + C[i] + E[i] + A[j] + B[j] + C[j] + E[j];
    }
    CHECK_EQ(run(add(s, uop_flip(s, 1)), want, D).kernels, 2);
  }

  // Producers are decided first: p's two buffers count in q, which then reads
  // four and is kept.
  TEST_BEGIN("realize-decisions/a-dropped-buffer-counts-its-inputs");
  {
    Term p = add(vec(A), vec(B));
    Term q = add(add(add(p, uop_flip(p, 1)), vec(C)), vec(E));
    f32  h[D];
    for (u32 i = 0; i < D; i++) {
      u32 j = D - 1 - i;
      h[i] = A[i] + B[i] + A[j] + B[j] + C[i] + E[i];
    }
    for (u32 i = 0; i < D; i++) {
      want[i] = h[i] + h[D - 1 - i];
    }
    CHECK_EQ(run(add(q, uop_flip(q, 1)), want, D).kernels, 2);
  }

  // A row sum read back over its row ends the row's range, so it is a buffer of
  // one element per row (indexing.py:270-276).
  TEST_BEGIN("realize-decisions/a-row-reduce-is-a-buffer");
  {
    Term x = mat(A);
    u32  k[2] = { N, 1 };
    u32  e[2] = { N, D };
    Term s = uop_expand(uop_reshape(uop_reduce(REDUCE_SUM, 1, x), 2, k), 2, e);
    for (u32 r = 0; r < N; r++) {
      f32 sum = 0.0f;
      for (u32 c = 0; c < D; c++) {
        sum += A[r * D + c];
      }
      for (u32 c = 0; c < D; c++) {
        want[r * D + c] = A[r * D + c] + sum;
      }
    }
    Run r = run(add(x, s), want, N * D);
    CHECK_EQ(r.kernels, 2);
    CHECK_EQ(r.inner_numel, N);
  }

  // A broadcast row read at two offsets: the row realizes, not its N copies.
  TEST_BEGIN("realize-decisions/a-diverging-broadcast-realizes-its-source");
  {
    Term s  = add(add(add(vec(A), vec(B)), vec(C)), vec(E));
    Term bs = broadcast_row(s);
    u32  l[4] = { 0, N, 0, 3 };
    u32  h[4] = { 0, N, 2, 5 };
    Term root = add(uop_shrink(add(mat(A), bs), 2, l), uop_shrink(add(mat(B), bs), 2, h));
    for (u32 r = 0; r < N; r++) {
      for (u32 c = 0; c < 3; c++) {
        f32 s0 = A[c] + B[c] + C[c] + E[c];
        f32 s2 = A[c + 2] + B[c + 2] + C[c + 2] + E[c + 2];
        want[r * 3 + c] = A[r * D + c] + s0 + B[r * D + c + 2] + s2;
      }
    }
    Run r = run(root, want, N * 3);
    CHECK_EQ(r.kernels, 2);
    CHECK_EQ(r.inner_numel, D);
  }

  // A computed operand of a matmul stays a buffer, which BLAS reads, through the
  // views between them too.
  TEST_BEGIN("realize-decisions/a-contraction-operand-is-kept");
  {
    Term p    = add(vec(A), vec(B));
    u32  l[2] = { 0, D - 2 };
    u32  m[2] = { 1, D - 1 };
    u32  r1[2] = { 1, D - 2 };
    u32  e2[2] = { 3, D - 2 };
    Term w0   = uop_expand(uop_reshape(uop_shrink(p, 1, l), 2, r1), 2, e2);
    Term w1   = uop_expand(uop_reshape(uop_shrink(p, 1, m), 2, r1), 2, e2);
    Term k    = leaf(2, 3, D - 2, C);
    Term root = add(uop_reduce(REDUCE_SUM, 1, mul(w0, k)), uop_reduce(REDUCE_SUM, 1, mul(w1, k)));
    for (u32 o = 0; o < 3; o++) {
      want[o] = 0.0f;
      for (u32 i = 0; i < D - 2; i++) {
        want[o] += (A[i] + B[i] + A[i + 1] + B[i + 1]) * C[o * (D - 2) + i];
      }
    }
    CHECK(run(root, want, 3).inner_numel == D);
  }

  // The same with the products permuted before the sum, as a convolution's weight
  // gradient has them.
  TEST_BEGIN("realize-decisions/an-operand-of-permuted-products-is-kept");
  {
    Term p     = broadcast_row(add(vec(A), vec(B)));
    u32  pm[2] = { 1, 0 };
    Term root  = uop_reduce(REDUCE_SUM, 0, uop_permute(mul(p, mat(C)), 2, pm));
    for (u32 r = 0; r < N; r++) {
      want[r] = 0.0f;
      for (u32 c = 0; c < D; c++) {
        want[r] += (A[c] + B[c]) * C[r * D + c];
      }
    }
    Run r = run(root, want, N);
    CHECK_EQ(r.kernels, 2);
    CHECK_EQ(r.inner_numel, D);
  }

  // A scale that is constant over the sum is no operand BLAS reads, nor is a dot
  // product's: both are computed in the sum.
  TEST_BEGIN("realize-decisions/a-scale-and-a-dot-product-operand-are-computed");
  {
    u32  k[2] = { N, 1 };
    u32  e[2] = { N, D };
    Term s    = add(leaf(1, N, 0, A), leaf(1, N, 0, B));
    Term h    = add(mat(C), mat(E));
    Term root = uop_reduce(REDUCE_SUM, 1, mul(mul(mat(A), h), uop_expand(uop_reshape(s, 2, k), 2, e)));
    for (u32 r = 0; r < N; r++) {
      want[r] = 0.0f;
      for (u32 c = 0; c < D; c++) {
        want[r] += A[r * D + c] * (C[r * D + c] + E[r * D + c]) * (A[r] + B[r]);
      }
    }
    CHECK_EQ(run(root, want, N).kernels, 1);
  }

  // Only a computed operand is: the 7 and the row w, which both sums read at their
  // own indices, are read in place.
  TEST_BEGIN("realize-decisions/a-contraction-reads-constants-and-views-in-place");
  {
    f32 floor = 7.0f;
    u32 bits;
    memcpy(&bits, &floor, sizeof bits);
    Term seven = uop_const(DT_FP32, bits);
    Term x     = mat(A);
    Term y     = mat(C);
    Term w     = broadcast_row(uop_flip(vec(B), 1));
    Term hx    = uop_where(uop_binary(UOP_CMPLT, seven, x), x, seven);
    Term hy    = uop_where(uop_binary(UOP_CMPLT, seven, y), y, seven);
    Term root  = add(uop_reduce(REDUCE_SUM, 1, mul(hx, w)), uop_reduce(REDUCE_SUM, 1, mul(hy, w)));
    for (u32 r = 0; r < N; r++) {
      want[r] = 0.0f;
      for (u32 c = 0; c < D; c++) {
        f32 a = A[r * D + c], b = C[r * D + c];
        want[r] += ((a > floor ? a : floor) + (b > floor ? b : floor)) * B[D - 1 - c];
      }
    }
    CHECK_EQ(run(root, want, N).kernels, 3);
  }

  // A vector's normalization e * -sum(e), e = (x - max(x))^2.  The scalar reduces
  // have no output axis and an op right below a broadcast is not realized for it
  // (indexing.py:221-223, 276), so each is computed in its reader, and e, which
  // holds a reduce of x, is kept.
  TEST_BEGIN("realize-decisions/a-scalar-below-a-broadcast-is-no-buffer");
  {
    u32  one[1] = { 1 };
    u32  all[1] = { D };
    Term x      = vec(A);
    Term max    = uop_reshape(uop_reduce(REDUCE_MAX, 0, x), 1, one);
    Term d      = add(x, uop_expand(uop_unary(UOP_NEG, max), 1, all));
    Term e      = mul(d, d);
    Term sum    = uop_reshape(uop_reduce(REDUCE_SUM, 0, e), 1, one);
    f32  total  = 0.0f;
    for (u32 i = 0; i < D; i++) {
      want[i] = (A[i] - A[D - 1]) * (A[i] - A[D - 1]);
      total  += want[i];
    }
    for (u32 i = 0; i < D; i++) {
      want[i] *= -total;
    }
    CHECK_EQ(run(mul(e, uop_expand(uop_unary(UOP_NEG, sum), 1, all)), want, D).kernels, 2);
  }

  // A reduce with one reader is computed in it, whatever else the reader reads,
  // and so is a reduce of another kind (indexing.py:245-276).
  TEST_BEGIN("realize-decisions/a-reduce-with-one-reader-is-no-buffer");
  {
    Term s = uop_reduce(REDUCE_SUM, 1, mat(A));
    for (u32 r = 0; r < N; r++) {
      f32 sum = 0.0f;
      for (u32 c = 0; c < D; c++) {
        sum += A[r * D + c];
      }
      want[r] = sum * C[r];
    }
    CHECK_EQ(run(mul(s, leaf(1, N, 0, C)), want, N).kernels, 1);
    want[0] = 0.0f;
    for (u32 r = 0; r < N; r++) {
      want[0] += A[r * D + D - 1];
    }
    CHECK_EQ(run(uop_reduce(REDUCE_SUM, 0, uop_reduce(REDUCE_MAX, 1, mat(A))), want, 1).kernels, 1);
  }

  // A sum of row sums is one kernel over the matrix while the row sums have no
  // other reader; with one, both read the N row sums, not the N * D products under
  // them (codegen/rangeify.py:74-93 at 3f62a5df).  The total is a scalar, which its
  // reader computes.
  TEST_BEGIN("realize-decisions/a-sum-of-sums");
  for (u32 shared = 0; shared < 2; shared++) {
    Term s     = uop_reduce(REDUCE_SUM, 1, mul(mat(A), mat(B)));
    Term total = uop_reduce(REDUCE_SUM, 0, s);
    f32  sums[N], all = 0.0f;
    for (u32 r = 0; r < N; r++) {
      sums[r] = 0.0f;
      for (u32 c = 0; c < D; c++) {
        sums[r] += A[r * D + c] * B[r * D + c];
      }
      all += sums[r];
    }
    if (!shared) {
      CHECK_EQ(run(total, &all, 1).kernels, 1);
      continue;
    }
    u32  one[1] = { 1 }, rows[1] = { N };
    Term wide   = uop_expand(uop_reshape(total, 1, one), 1, rows);
    for (u32 r = 0; r < N; r++) {
      want[r] = sums[r] - 2.0f * all;
    }
    Run got = run(add(s, mul(wide, uop_const(DT_FP32, 0xC0000000u))), want, N);
    CHECK_EQ(got.kernels, 2);
    CHECK_EQ(got.inner_numel, N);
  }

  // The same with the sums and their total realized together, as two results.
  TEST_BEGIN("realize-decisions/a-sum-of-a-result");
  {
    Term s     = uop_reduce(REDUCE_SUM, 1, mul(mat(A), mat(B)));
    Term it[2] = { s, uop_reduce(REDUCE_SUM, 0, s) };
    u32  k0    = KERNELS_NEXT;
    Term done  = thvm_realize(term_new_ctr(0, it, 2));
    CHECK_EQ(KERNELS_NEXT - k0, 2);
    CHECK_EQ(KERNELS[KERNELS_NEXT - 1].output_numel, 1);
    CHECK_EQ(KERNELS[KERNELS_NEXT - 1].n_inputs, 1);
    f32 got = 0.0f, all = 0.0f;
    Term t  = term_resolve(term_ctr_at(done, 1));
    CHECK_EQ(term_tag(t), TAG_TEN);
    CPU_BACKEND.buf_read(TENS[term_val(t)].buf_id, &got, sizeof got);
    for (u32 i = 0; i < N * D; i++) {
      all += A[i] * B[i];
    }
    CHECK(got == all);
  }

  // Two results realized together that read one row sum: tinygrad walks both at
  // once, and their ranges differ, so the sum is one buffer of N elements.  A sum
  // of two buffers with no reduce is computed in each.
  TEST_BEGIN("realize-decisions/a-reduce-two-results-read-is-a-buffer");
  for (u32 reduce = 0; reduce < 2; reduce++) {
    Term s     = reduce ? uop_reduce(REDUCE_SUM, 1, mat(A)) : add(leaf(1, N, 0, A), leaf(1, N, 0, B));
    Term it[2] = { mul(s, leaf(1, N, 0, C)), mul(s, leaf(1, N, 0, E)) };
    u32  k0    = KERNELS_NEXT;
    Term done  = thvm_realize(term_new_ctr(0, it, 2));
    CHECK_EQ(KERNELS_NEXT - k0, reduce ? 3 : 2);
    for (u32 i = 0; i < 2; i++) {
      Term t = term_resolve(term_ctr_at(done, i));
      CHECK_EQ(term_tag(t), TAG_TEN);
      f32 got[N] = { 0 };
      if (term_tag(t) == TAG_TEN) {
        CPU_BACKEND.buf_read(TENS[term_val(t)].buf_id, got, sizeof got);
      }
      for (u32 r = 0; r < N; r++) {
        f32 sum = reduce ? 0.0f : A[r] + B[r];
        for (u32 c = 0; reduce && c < D; c++) {
          sum += A[r * D + c];
        }
        CHECK(got[r] == sum * (i == 0 ? C[r] : E[r]));
      }
    }
  }

  // A computed row that two results' contractions read through one view, shifted
  // by a pad or not: the row is the buffer, never its N copies.
  TEST_BEGIN("realize-decisions/a-view-two-results-read-is-no-buffer");
  for (u32 shift = 0; shift < 2; shift++) {
    u32  cut[2] = { 0, D - shift };
    u32  pad[2] = { shift, 0 };
    u32  pm[2]  = { 1, 0 };
    Term p      = add(vec(A), vec(B));
    Term v      = uop_permute(broadcast_row(shift ? uop_pad(uop_shrink(p, 1, cut), 1, pad) : p), 2, pm);
    Term it[2]  = { uop_reduce(REDUCE_SUM, 0, mul(v, leaf(2, D, N, C))),
                    uop_reduce(REDUCE_SUM, 0, mul(v, leaf(2, D, N, E))) };
    u32  k0     = KERNELS_NEXT;
    Term done   = thvm_realize(term_new_ctr(0, it, 2));
    CHECK_EQ(KERNELS_NEXT - k0, 3);
    for (u32 k = k0; k < KERNELS_NEXT; k++) {
      CHECK(KERNELS[k].output_numel <= D);
    }
    for (u32 i = 0; i < 2; i++) {
      Term t = term_resolve(term_ctr_at(done, i));
      CHECK_EQ(term_tag(t), TAG_TEN);
      f32 got[N] = { 0 };
      if (term_tag(t) == TAG_TEN) {
        CPU_BACKEND.buf_read(TENS[term_val(t)].buf_id, got, sizeof got);
      }
      for (u32 r = 0; r < N; r++) {
        f32 sum = 0.0f;
        for (u32 c = shift; c < D; c++) {
          sum += (A[c - shift] + B[c - shift]) * (i == 0 ? C : E)[c * N + r];
        }
        CHECK(got[r] == sum);
      }
    }
  }

  // The sums of 40 tensors, one kernel, which compiles.
  TEST_BEGIN("realize-decisions/many-reduces-share-a-kernel");
  {
    Term root = 0;
    memset(want, 0, sizeof want);
    for (u32 i = 0; i < 40; i++) {
      f32 x[N * D];
      for (u32 k = 0; k < N * D; k++) {
        x[k] = A[k] + (f32)i;
        want[k / D] += x[k];
      }
      Term s = uop_reduce(REDUCE_SUM, 1, mat(x));
      root   = i == 0 ? s : add(root, s);
    }
    CHECK_EQ(run(root, want, N).kernels, 1);
    CHECK_EQ(cg_kernel_dispatch_kind(KERNELS_NEXT - 1), KDISPATCH_JIT);
  }

  // The stored value is itself a transpose: a reshape of it that two matmuls read
  // is a view of that buffer, never a copy.
  TEST_BEGIN("realize-decisions/a-view-of-a-stored-transpose-is-no-buffer");
  {
    u32  pm[2] = { 1, 0 };
    u32  rs[3] = { N, D, 1 };
    u32  rw[3] = { 1, D, 3 };
    u32  ex[3] = { N, D, 3 };
    Term p     = uop_permute(add(mat(A), mat(B)), 2, pm);
    Term v     = uop_reshape(p, 3, rs);
    Term it[3] = { 0, 0, uop_reduce(REDUCE_SUM, 0, p) };
    for (u32 i = 0; i < 2; i++) {
      Term w = uop_expand(uop_reshape(leaf(2, D, 3, i == 0 ? C : E), 3, rw), 3, ex);
      it[i]  = uop_reduce(REDUCE_SUM, 1, mul(uop_expand(v, 3, ex), w));
    }
    u32  k0    = KERNELS_NEXT;
    Term done  = thvm_realize(term_new_ctr(0, it, 3));
    CHECK_EQ(KERNELS_NEXT - k0, 4);
    for (u32 i = 0; i < 3; i++) {
      Term t    = term_resolve(term_ctr_at(done, i));
      u32  cols = i == 2 ? 1 : 3;
      CHECK_EQ(term_tag(t), TAG_TEN);
      f32 got[N * 3] = { 0 };
      if (term_tag(t) == TAG_TEN) {
        CPU_BACKEND.buf_read(TENS[term_val(t)].buf_id, got, N * cols * sizeof(f32));
      }
      for (u32 o = 0; o < N * cols; o++) {
        f32 sum = 0.0f;
        for (u32 c = 0; c < D; c++) {
          u32 flat = i == 2 ? c * N + o : (o / 3) * D + c;   // into p's rows
          u32 at   = (flat % N) * D + flat / N;
          sum += (A[at] + B[at]) * (i == 2 ? 1.0f : (i == 0 ? C : E)[c * 3 + o % 3]);
        }
        CHECK(got[o] == sum);
      }
    }
  }

  TEST_REPORT();
}
