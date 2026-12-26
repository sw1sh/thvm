// backend/cpu/blas.c - recognise matmul-shaped kernels in the lifted UOp DAG, a matmul
// here and the products of more axes in blas_slices.c, and run them in cblas: Apple
// Accelerate on macOS, OpenBLAS or BLIS on Linux.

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

// Kernels BLAS took, read by tests.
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

// C = A . B, or C += A . B with `more`.
static void blas_emit_gemm(u32 dt, u32 M, u32 N, u32 K, u32 ldA, u32 ldB, u32 ldC,
                           u32 trans_a, u32 trans_b, void const *A, void const *B, int more, void *C) {
  enum CBLAS_TRANSPOSE transA = trans_a ? CblasTrans : CblasNoTrans;
  enum CBLAS_TRANSPOSE transB = trans_b ? CblasTrans : CblasNoTrans;
  if (dt == DT_FP32) {
    cblas_sgemm(CblasRowMajor, transA, transB, (int)M, (int)N, (int)K,
                1.0f, (float const *)A, (int)ldA, (float const *)B, (int)ldB, more ? 1.0f : 0.0f, (float *)C, (int)ldC);
  } else {
    cblas_dgemm(CblasRowMajor, transA, transB, (int)M, (int)N, (int)K,
                1.0, (double const *)A, (int)ldA, (double const *)B, (int)ldB, more ? 1.0 : 0.0, (double *)C, (int)ldC);
  }
}

// The classifier plus the checks that need no buffer, shared by the dispatcher and
// cpu_blas_takes.
static int blas_gemm_shape(KernelEntry const *ke, UopDagGemmShape *g, u32 *ldC) {
  if (ke->cached_lift.store_root == 0) return 0;
  if (!uop_dag_classify_matmul_shape(ke->cached_lift.store_root, ke, g)) return 0;
  // cblas has no bf16 GEMM (the classifier admits bf16 for the Metal
  // tensor-core path), so a bf16 matmul is blas_slices.c's, in floats.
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
                 CPU_BUFS[a_buf].data, CPU_BUFS[b_buf].data, 0, CPU_BUFS[out_buf_id].data);
  BLAS_GEMM_DISPATCH_DAG++;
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
  UopDagGemmShape gemm;
  u32             ldC;
  return blas_gemm_shape(ke, &gemm, &ldC) || blas_slices_takes(ke);
}

// KDISPATCH_BLAS_GEMM, for the profiler, when a route ran; 0 otherwise.
fn int cpu_blas_dispatch(KernelEntry *ke, u32 *in_buf_ids, u32 out_buf_id) {
  if (blas_disabled()) return 0;
  int took = blas_try_gemm(ke, in_buf_ids, out_buf_id) || blas_try_slices(ke, in_buf_ids, out_buf_id);
  return took ? KDISPATCH_BLAS_GEMM : 0;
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
