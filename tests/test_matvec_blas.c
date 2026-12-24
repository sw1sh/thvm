// A vector-times-matrix out{1,N} = a{1,K} @ B{K,N} (the M==1 leading-unit
// row) must dispatch through cblas_sgemm (M=1), not the slow scalar walk:
// the lift elides the unit M row, and the matmul classifier takes the
// result as a unit-axis GEMM.  The single-token-decode projections and the
// LM-head matvec ([1,50257] ~40 ms scalar vs ~ms on cblas) are this shape.
#include "../src/thvm.c"
#include "test.h"
static u32 ten(u32 d0, u32 d1, float fill) {
  Shape sh = {0}; sh.ndim = 2; sh.dims[0] = d0; sh.dims[1] = d1;
  u32 t = tensor_alloc(&CPU_BACKEND, sh, DT_FP32);
  u32 n = TENS[t].view.numel; float *b = malloc(n*4);
  for (u32 i=0;i<n;i++) b[i]=fill; CPU_BACKEND.buf_write(TENS[t].buf_id,b,n*4); free(b);
  return t;
}
// realize {M,N} matmul of ones; return (#value mismatches), report BLAS fired.
static int check(u32 M, u32 K, u32 N, u64 *gemm) {
  Term A = term_new(0,TAG_TEN,DT_FP32, ten(M, K, 1.0f));
  Term B = term_new(0,TAG_TEN,DT_FP32, ten(K, N, 1.0f));
  u32 mk1[3]={M,K,1}, mkn[3]={M,K,N}, _kn[3]={1,K,N};
  Term ae = uop_expand(uop_reshape(A,3,mk1), 3, mkn);
  Term be = uop_expand(uop_reshape(B,3,_kn), 3, mkn);
  Term mm = uop_reduce(REDUCE_SUM, 1, uop_binary(UOP_MUL, ae, be));  // {M,N}
  u64 g0 = cpu_blas_gemm_dispatch_dag_count();
  Term r = term_resolve(thvm_realize(mm));
  *gemm = cpu_blas_gemm_dispatch_dag_count() - g0;
  float *out = malloc((u64)M*N*4);
  TENS[(u32)term_val(r)].backend->buf_read(TENS[(u32)term_val(r)].buf_id, out, (u64)M*N*4);
  int bad = 0;
  for (u32 i=0;i<M*N;i++) if (!(out[i] > K-0.1f && out[i] < K+0.1f)) bad++;
  free(out); return bad;
}

// Matmuls with an operand read through a reshape, or rows in two axes.  `lhs` and
// `rhs` are {K,M,1} and {K,1,N}, or both with K last; out is M x N row-major.
static f32 at(u32 i) { return (f32)((i * 37u) % 101u) / 16.0f - 3.0f; }
static Term filled(u32 d0, u32 d1) {
  u32 t = ten(d0, d1, 0.0f);
  f32 *b = malloc((size_t)d0 * d1 * sizeof *b);
  for (u32 i = 0; i < d0 * d1; i++) b[i] = at(i);
  CPU_BACKEND.buf_write(TENS[t].buf_id, b, (u64)d0 * d1 * sizeof *b);
  free(b);
  return term_new(0, TAG_TEN, DT_FP32, t);
}
static Term spread(Term t, u32 n, u32 const *shape, u32 const *full) {
  return uop_expand(uop_reshape(t, n, shape), n, full);
}
static int check_folded(char const *what, Term mm, u32 M, u32 N, f32 const *want) {
  u64  g0 = cpu_blas_gemm_dispatch_dag_count();
  Term r  = term_resolve(thvm_realize(mm));
  u64  gemm = cpu_blas_gemm_dispatch_dag_count() - g0;
  f32 *out = malloc((size_t)M * N * sizeof *out);
  TENS[(u32)term_val(r)].backend->buf_read(TENS[(u32)term_val(r)].buf_id, out, (u64)M * N * sizeof *out);
  u32 bad = 0;
  for (u32 i = 0; i < M * N; i++) bad += !(fabsf(out[i] - want[i]) <= 1e-3f);
  free(out);
  printf("  %s: bad=%u gemm=%llu\n", what, bad, (unsigned long long)gemm);
  return bad != 0 || (HAVE_BLAS && gemm == 0);
}
static int folded(void) {
  enum { K = 40, M = 6, N = 20 };
  static f32 ab[M * N], ba[K * M];
  int bad = 0;
  for (u32 m = 0; m < M; m++) {
    for (u32 n = 0; n < N; n++) {
      for (u32 k = 0; k < K; k++) ab[m * N + n] += at(k * M + m) * at(k * N + n);
    }
    for (u32 k = 0; k < K; k++) {
      for (u32 n = 0; n < N; n++) ba[k * M + m] += at(k * N + n) * at(m * N + n);
    }
  }
  // x{K,M}^T . y{4K,N/4} read as {K,N}
  Term x = filled(K, M), y = filled(4 * K, N / 4);
  u32  full[3] = { K, M, N }, xs[3] = { K, M, 1 }, ys[3] = { K, 1, N };
  bad += check_folded("reshaped right operand",
                      uop_reduce(REDUCE_SUM, 0, uop_binary(UOP_MUL, spread(x, 3, xs, full), spread(y, 3, ys, full))),
                      M, N, ab);
  // the same with its rows in two axes
  u32 full4[4] = { K, 2, M / 2, N }, x4[4] = { K, 2, M / 2, 1 }, y4[4] = { K, 1, 1, N };
  bad += check_folded("rows in two axes",
                      uop_reduce(REDUCE_SUM, 0, uop_binary(UOP_MUL, spread(x, 4, x4, full4), spread(y, 4, y4, full4))),
                      M, N, ab);
  // y read as {K,N} . w{M,N}^T
  Term w = filled(M, N);
  u32  fullr[3] = { K, M, N }, wl[3] = { 1, M, N }, yl[3] = { K, 1, N };
  bad += check_folded("reshaped left operand",
                      uop_reduce(REDUCE_SUM, 2, uop_binary(UOP_MUL, spread(w, 3, wl, fullr), spread(y, 3, yl, fullr))),
                      K, M, ba);
  return bad;
}

int main(void){ thvm_init(); int f=0;
  TEST_BEGIN("blas/matvec-leading-unit-axis");
  u64 g2=0, g1=0, glm=0;
  int b2  = check(2, 64, 300, &g2);     // control: M=2 (matmul GEMM)
  int b1  = check(1, 64, 300, &g1);     // M=1 vec x mat
  int blm = check(1, 768, 50257, &glm); // real LM-head shape
  printf("  M=2 ctrl: bad=%d gemm=%llu | M=1: bad=%d gemm=%llu | LM-head: bad=%d gemm=%llu\n",
         b2, (unsigned long long)g2, b1, (unsigned long long)g1, blm, (unsigned long long)glm);
  if (b2 || b1 || blm) f++;                  // numerics
  if (HAVE_BLAS && (g2==0 || g1==0 || glm==0)) {  // BLAS must fire on each
    printf("  (BLAS did not fire on an M=1 matvec)\n"); f++;
  }
  TEST_BEGIN("blas/folded-axes");
  f += folded();
  printf("  %s (%d failures)\n", f==0?"ok":"FAIL", f); return f==0?0:1; }
