// backend/cpu/blas.c - recognise matmul-shaped kernels (gemm, batched gemm,
// contraction, a convolution and its gradients) in the lifted UOp DAG
// (uop_dag_classify_*, blas_slices.c) and run them in cblas: Apple Accelerate on
// macOS, OpenBLAS or BLIS on Linux.

// A cross build without Apple's SDK (zig cc -target aarch64-macos, for the
// paclet's FindProof) has no vecLib and runs without BLAS.
#if defined(__APPLE__) && __has_include(<vecLib/cblas_new.h>)
#ifndef ACCELERATE_NEW_LAPACK
#define ACCELERATE_NEW_LAPACK 1
#endif
// The cblas sub-header, not the Accelerate.h umbrella: Xcode 26 SDKs ship a
// Sparse header that fails to compile from C.
#include <vecLib/cblas_new.h>
#define HAVE_BLAS 1
#elif defined(THVM_HAVE_CBLAS)
// The Makefile defines THVM_HAVE_CBLAS when it finds OpenBLAS or BLIS
// (THVM_CBLAS=0 opts out); without it matmuls run as JIT loops, ~60x slower.
#include <cblas.h>
#define HAVE_BLAS 1
#else
#define HAVE_BLAS 0
#endif

#if HAVE_BLAS

// GEMM and batched-GEMM dispatches, read by tests.
static u64 BLAS_GEMM_DISPATCH_DAG = 0;

// 1 iff getenv(name) starts with '1', read once into *slot (-1 = unread).
static int env_flag_on(int *slot, const char *name) {
  if (*slot == -1) {
    char const *e = getenv(name);
    *slot = (e != NULL && e[0] == '1') ? 1 : 0;
  }
  return *slot;
}

fn u64 cpu_blas_gemm_dispatch_dag_count(void) {
  return BLAS_GEMM_DISPATCH_DAG;
}
fn void cpu_blas_gemm_dispatch_counters_reset(void) {
  BLAS_GEMM_DISPATCH_DAG = 0;
}

static void blas_emit_gemm(u32 dt, u32 M, u32 N, u32 K,
                           u32 ldA, u32 ldB, u32 ldC,
                           u32 trans_a, u32 trans_b,
                           u32 a_buf, u32 b_buf, u32 out_buf_id) {
  enum CBLAS_TRANSPOSE transA = trans_a ? CblasTrans : CblasNoTrans;
  enum CBLAS_TRANSPOSE transB = trans_b ? CblasTrans : CblasNoTrans;
  if (dt == DT_FP32) {
    float const *A = (float const *)CPU_BUFS[a_buf].data;
    float const *B = (float const *)CPU_BUFS[b_buf].data;
    float       *C = (float       *)CPU_BUFS[out_buf_id].data;
    cblas_sgemm(CblasRowMajor, transA, transB,
                (int)M, (int)N, (int)K,
                1.0f, A, (int)ldA, B, (int)ldB,
                0.0f, C, (int)ldC);
  } else {
    double const *A = (double const *)CPU_BUFS[a_buf].data;
    double const *B = (double const *)CPU_BUFS[b_buf].data;
    double       *C = (double       *)CPU_BUFS[out_buf_id].data;
    cblas_dgemm(CblasRowMajor, transA, transB,
                (int)M, (int)N, (int)K,
                1.0, A, (int)ldA, B, (int)ldB,
                0.0, C, (int)ldC);
  }
}

// Each route's classifier plus the checks that need no buffer, shared by
// the route's dispatcher and cpu_blas_takes.

static int blas_gemm_shape(KernelEntry const *ke, UopDagGemmShape *g, u32 *ldC) {
  if (ke->cached_lift.store_root == 0) return 0;
  if (!uop_dag_classify_matmul_shape(ke->cached_lift.store_root, ke, g)) {
    if (!uop_dag_classify_folded_gemm(ke->cached_lift.store_root, ke, g)) return 0;
    *ldC = g->N;
    return 1;
  }
  // cblas has no bf16 GEMM (the classifier admits bf16 for the Metal
  // tensor-core path), so a bf16 matmul falls through to the walker.
  if (g->dtype != DT_FP32 && g->dtype != DT_FP64) return 0;
  // A symbolic (kvar) dim runs at its bound value; buffers are sized at the
  // kvar's upper bound, so the GEMM fills the first M rows.
  g->M   = kvar_extent_runtime(g->M);
  g->N   = kvar_extent_runtime(g->N);
  g->K   = kvar_extent_runtime(g->K);
  g->ldA = kvar_extent_runtime(g->ldA);
  g->ldB = kvar_extent_runtime(g->ldB);
  // The output's row stride, not N: a symbolic-seq output is allocated at the
  // kvar's upper bound, so its stride can exceed the runtime N.
  *ldC = ke->output_tid != 0 ? (u32)TENS[ke->output_tid].view.strides[0] : 0;
  if (*ldC == 0) *ldC = g->N;
  return g->N > 1;
}

static int blas_batched_gemm_shape(KernelEntry const *ke,
                                   UopDagBatchedGemmShape *g) {
  if (ke->cached_lift.store_root == 0) return 0;
  if (!uop_dag_classify_batched_gemm(ke->cached_lift.store_root, ke, g)) {
    return 0;
  }
  return g->dtype == DT_FP32 && (g->N >= 2 || g->M >= 2);
}

static int blas_contraction_shape(KernelEntry const *ke,
                                  UopDagContractionShape *c) {
  if (ke->cached_lift.store_root == 0) return 0;
  if (!uop_dag_classify_contraction_shape(ke->cached_lift.store_root, ke, c)) {
    return 0;
  }
  // Skip degenerate shapes a simpler classifier handles better.
  if (c->K < 2) return 0;
  if (c->inner_M < 2 && c->N < 2) return 0;
  return c->dtype == DT_FP32;
}

static int blas_try_gemm(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  UopDagGemmShape gemm;
  u32 ldC;
  if (!blas_gemm_shape(ke, &gemm, &ldC)) return 0;
  u32 a_buf = in_buf_ids[gemm.a_input];
  u32 b_buf = in_buf_ids[gemm.b_input];
  if (a_buf == 0 || b_buf == 0) return 0;
  u32 elem_bytes = (gemm.dtype == DT_FP32) ? sizeof(float) : sizeof(double);
  u32 a_elems = (u32)(CPU_BUFS[a_buf].nbytes / elem_bytes);
  u32 b_elems = (u32)(CPU_BUFS[b_buf].nbytes / elem_bytes);
  if (a_elems < (u64)gemm.M * gemm.K) return 0;
  if (b_elems < (u64)gemm.K * gemm.N) return 0;
  blas_emit_gemm(gemm.dtype, gemm.M, gemm.N, gemm.K, gemm.ldA, gemm.ldB, ldC,
                 gemm.flags & 1u, gemm.flags & 2u,
                 a_buf, b_buf, out_buf_id);
  BLAS_GEMM_DISPATCH_DAG++;
  return 1;
}

// A{batch,M,K} . B{batch,K,N} as one sgemm per batch (multi-head attention);
// ld, trans and batch strides come from the permuted views' addresses.
static int blas_try_batched_gemm(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  UopDagBatchedGemmShape g;
  if (!blas_batched_gemm_shape(ke, &g)) return 0;
  u32 a_buf = in_buf_ids[g.a_input], b_buf = in_buf_ids[g.b_input];
  if (a_buf == 0 || b_buf == 0) return 0;
  u32 esz = sizeof(float);
  u64 a_elems = (u64)(CPU_BUFS[a_buf].nbytes / esz);
  u64 b_elems = (u64)(CPU_BUFS[b_buf].nbytes / esz);
  u64 o_elems = (u64)(CPU_BUFS[out_buf_id].nbytes / esz);
  if (a_elems < (u64)(g.batch - 1) * g.batch_stride_a + g.a_span) return 0;
  if (b_elems < (u64)(g.batch - 1) * g.batch_stride_b + g.b_span) return 0;
  if (o_elems < (u64)(g.batch - 1) * g.batch_stride_c + g.c_span) return 0;
  enum CBLAS_TRANSPOSE tA = g.transA ? CblasTrans : CblasNoTrans;
  enum CBLAS_TRANSPOSE tB = g.transB ? CblasTrans : CblasNoTrans;
  float const *A = (float const *)CPU_BUFS[a_buf].data;
  float const *B = (float const *)CPU_BUFS[b_buf].data;
  float       *C = (float       *)CPU_BUFS[out_buf_id].data;
  for (u32 bi = 0; bi < g.batch; bi++) {
    cblas_sgemm(CblasRowMajor, tA, tB, (int)g.M, (int)g.N, (int)g.K,
                1.0f, A + (u64)bi * g.batch_stride_a, (int)g.ldA,
                      B + (u64)bi * g.batch_stride_b, (int)g.ldB,
                0.0f, C + (u64)bi * g.batch_stride_c, (int)g.ldC);
  }
  BLAS_GEMM_DISPATCH_DAG++;
  return 1;
}

// out[M_outer, M_inner, N] = sum_K W[K, N] * G[M_outer, K, M_inner] (the
// conv-backward x-grad) as one sgemm per M_outer slice, G transposed.
static int blas_try_contraction(KernelEntry *ke, u32 *in_buf_ids,
                                u32 out_buf_id) {
  UopDagContractionShape c;
  if (!blas_contraction_shape(ke, &c)) return 0;
  u32 a_buf = in_buf_ids[c.a_input];
  u32 b_buf = in_buf_ids[c.b_input];
  if (a_buf == 0 || b_buf == 0) return 0;
  u32 esz = sizeof(float);
  u64 a_elems = (u64)(CPU_BUFS[a_buf].nbytes / esz);
  u64 b_elems = (u64)(CPU_BUFS[b_buf].nbytes / esz);
  u64 o_elems = (u64)(CPU_BUFS[out_buf_id].nbytes / esz);
  u64 a_need = (u64)c.K * c.N;
  u64 b_need = (u64)c.batch * c.K * c.inner_M;
  u64 o_need = (u64)c.batch * c.inner_M * c.N;
  if (a_elems < a_need) return 0;
  if (b_elems < b_need) return 0;
  if (o_elems < o_need) return 0;

  float const *W_base   = (float const *)CPU_BUFS[a_buf].data;
  float const *G_base   = (float const *)CPU_BUFS[b_buf].data;
  float       *OUT_base = (float       *)CPU_BUFS[out_buf_id].data;
  for (u32 bi = 0; bi < c.batch; bi++) {
    float const *G_slice = G_base + (u64)bi * c.batch_stride_b;
    float       *C_slice = OUT_base + (u64)bi * c.batch_stride_c;
    cblas_sgemm(CblasRowMajor, CblasTrans, CblasNoTrans,
                (int)c.inner_M, (int)c.N, (int)c.K,
                1.0f, G_slice, (int)c.ldB,
                      W_base,  (int)c.ldA,
                0.0f, C_slice, (int)c.ldC);
  }
  return 1;
}

// THVM_CPU_BLAS_DISABLE=1 sends every kernel past BLAS, to bisect a classifier.
static int blas_disabled(void) {
  static int slot = -1;
  return env_flag_on(&slot, "THVM_CPU_BLAS_DISABLE");
}

// blas_slices.c
static int blas_slices_takes(KernelEntry const *ke);
static int blas_try_slices  (KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id);

// 1 iff cpu_blas_dispatch would take this kernel, judged before any buffer
// exists: hand_opts leaves these bare, as an UPCAST would hide the pattern.
fn int cpu_blas_takes(KernelEntry const *ke) {
  if (blas_disabled()) return 0;
  UopDagGemmShape        gemm;
  UopDagBatchedGemmShape batched;
  UopDagContractionShape contr;
  u32                    ldC;
  return blas_gemm_shape(ke, &gemm, &ldC) || blas_batched_gemm_shape(ke, &batched)
      || blas_contraction_shape(ke, &contr) || blas_slices_takes(ke);
}

// KDISPATCH_BLAS_GEMM, for the profiler, when a route ran; 0 otherwise.
fn int cpu_blas_dispatch(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  if (blas_disabled()) return 0;
  if (blas_try_gemm(ke, in_buf_ids, out_buf_id)) return KDISPATCH_BLAS_GEMM;
  if (blas_try_batched_gemm(ke, in_buf_ids, out_buf_id))
    return KDISPATCH_BLAS_GEMM;
  if (blas_try_contraction(ke, in_buf_ids, out_buf_id))
    return KDISPATCH_BLAS_GEMM;
  if (blas_try_slices(ke, in_buf_ids, out_buf_id))
    return KDISPATCH_BLAS_GEMM;
  return 0;
}

#else  // !HAVE_BLAS

fn int cpu_blas_dispatch(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  (void)ke; (void)in_buf_ids; (void)out_buf_id;
  return 0;
}

fn int cpu_blas_takes(KernelEntry const *ke) {
  (void)ke;
  return 0;
}

fn u64  cpu_blas_gemm_dispatch_dag_count   (void) { return 0; }
fn void cpu_blas_gemm_dispatch_counters_reset(void) {}

#endif
