// test_render_uop_cuda.c - Stage 1: CUDA render path.
//
// Mirrors test_render_uop_metal.c but for the CUDA target.  Builds the
// canonical matmul / softmax-tail / reduce UOp DAGs, renders each via
// cg_render_uop_kernel_cuda_root, and string-checks the output
// structure: the `extern "C" __global__` signature, the blockIdx/
// blockDim/threadIdx thread-builtin prologue, and the CUDA-specific
// OPT lowerings (WMMA fragments).
//
// This is render-only.  There is no CUDA toolchain on the dev Mac, so
// the emitted `.cu` is never compiled or run -- the rendered string is
// the assertion surface, exactly as test_render_uop.c's MSL grep
// fixtures.  Stage 2 (the src/backend/cuda/ runtime, pod-dependent)
// adds nvrtc compilation + dispatch.

#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"

static int contains(const char *haystack, const char *needle) {
  return strstr(haystack, needle) != NULL;
}

static int occurrences(const char *haystack, const char *needle) {
  int n = 0;
  for (const char *p = strstr(haystack, needle); p != NULL; p = strstr(p + 1, needle)) {
    n++;
  }
  return n;
}

// 1 iff the signature declares `const float *in<k>` as a whole parameter
// (not as the prefix of in<k>0..in<k>9).
static int declares_input(const char *src, u32 k) {
  char decl[32];
  int  len = snprintf(decl, sizeof(decl), "const float *in%u", k);
  for (const char *p = strstr(src, decl); p != NULL; p = strstr(p + 1, decl)) {
    if (p[len] < '0' || p[len] > '9') {
      return 1;
    }
  }
  return 0;
}

// Render `root` through the structural CUDA entry point into a heap
// buffer.  Caller frees.
static char *render_cuda(Term root, const char *name) {
  char *buf = NULL;
  size_t sz = 0;
  FILE *fp = open_memstream(&buf, &sz);
  if (fp == NULL) return NULL;
  cg_render_uop_kernel_cuda_root(root, name, fp);
  fclose(fp);
  return buf;
}

// C[m*N+n] = sum_k A[m*K+k] * B[k*N+n], every address packed, or A transposed.
static Term matmul(u32 dt_ab, u32 dt_c, u32 M, u32 N, u32 K, int a_trans) {
  u32  dims_c[2] = { M, N }, dims_a[2] = { a_trans ? K : M, a_trans ? M : K }, dims_b[2] = { K, N };
  Term C = uop_buffer_inst(UOP_SCOPE_GLOBAL, dt_c, 2, dims_c, 0);
  Term A = uop_buffer_inst(UOP_SCOPE_GLOBAL, dt_ab, 2, dims_a, 1);
  Term B = uop_buffer_inst(UOP_SCOPE_GLOBAL, dt_ab, 2, dims_b, 2);
  Term m = uop_range(0, KAX_LOOP, M), n = uop_range(1, KAX_LOOP, N), k = uop_range(2, KAX_REDUCE, K);
  Term cm = uop_const(DT_INT32, M), cn = uop_const(DT_INT32, N), ck = uop_const(DT_INT32, K);
  Term at = a_trans ? uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, k, cm), m)
                    : uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, m, ck), k);
  Term bt = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, k, cn), n);
  Term ct = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, m, cn), n);
  Term mul = uop_binary(UOP_MUL, uop_index_e(A, at), uop_index_e(B, bt));
  return uop_store(C, ct, kernel_reduce(REDUCE_SUM, /*axis=*/2, mul));
}

int main(void) {
  thvm_init();

  // === Signature + prologue ==========================================
  TEST_BEGIN("render-uop-cuda/elementwise-signature-and-prologue");
  // STORE(out[r], ADD(MUL(in0[r], in1[r]), 1.0f)) -- 1-output, 2-input.
  {
    u32 dimsOut[1] = { 256 };
    u32 dimsIn0[1] = { 256 };
    u32 dimsIn1[1] = { 256 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsOut, 0);
    Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsIn0, 1);
    Term in1 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsIn1, 2);
    Term r0  = uop_range(0, KAX_LOOP, 256);
    Term lda = uop_index_e(in0, r0);
    Term ldb = uop_index_e(in1, r0);
    Term mul = uop_binary(UOP_MUL, lda, ldb);
    Term one = uop_const(DT_FP32, 0x3F800000u);
    Term add = uop_binary(UOP_ADD, mul, one);
    Term st  = uop_store(out, r0, add);
    char *cu = render_cuda(st, "k_elw");
    CHECK(cu != NULL);
    // extern "C" __global__ signature, plain pointer args, no Metal
    // address-space qualifiers or [[ buffer(N) ]] attributes.
    CHECK(contains(cu, "extern \"C\" __global__ void k_elw"));
    CHECK(contains(cu, "float *out"));
    CHECK(contains(cu, "const float *in0"));
    CHECK(contains(cu, "const float *in1"));
    CHECK(!contains(cu, "[[ buffer"));
    CHECK(!contains(cu, "metal_stdlib"));
    CHECK(!contains(cu, "device "));
    // Thread-builtin prologue from CUDA launch builtins.
    CHECK(contains(cu, "blockIdx.x * blockDim.x + threadIdx.x"));
    CHECK(contains(cu, "uint tg  = blockIdx.x;"));
    CHECK(contains(cu, "uint tt  = threadIdx.x;"));
    CHECK(contains(cu, "uint sgi = threadIdx.x / 32u;"));
    free(cu);
  }

  // === Storage types ================================================
  // A bool is one byte in its buffer, so the pointer is too: a float pointer
  // wrote 4-byte 0.0/1.0 into a 1-byte-per-element buffer.  Each dtype gets the
  // C kernels' storage type (rmu_c_type_name).
  TEST_BEGIN("render-uop-cuda/storage-types-of-every-dtype");
  {
    u32 const   dts[]   = { DT_BOOL, DT_INT16, DT_UINT16, DT_UINT32, DT_UINT64, DT_FP64 };
    char const *names[] = { "unsigned char", "short", "unsigned short", "unsigned int",
                            "unsigned long long", "double" };
    u32 dims[1] = { 8 };
    for (u32 i = 0; i < 6; i++) {
      Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, dts[i], 1, dims, 0);
      Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, dts[i], 1, dims, 1);
      Term r0  = uop_range(0, KAX_LOOP, 8);
      char *cu = render_cuda(uop_store(out, r0, uop_index_e(in0, r0)), "k_ty");
      char want_out[64], want_in[64];
      snprintf(want_out, sizeof want_out, "    %s *out", names[i]);
      snprintf(want_in, sizeof want_in, "const %s *in0", names[i]);
      CHECK(cu != NULL && contains(cu, want_out) && contains(cu, want_in));
      free(cu);
    }
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_BOOL, 1, dims, 0);
    Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 1);
    Term r0  = uop_range(0, KAX_LOOP, 8);
    Term lt  = uop_binary(UOP_CMPLT, uop_const(DT_FP32, 0), uop_index_e(in0, r0));
    char *cu = render_cuda(uop_store(out, r0, lt), "k_lt");
    CHECK(cu != NULL && contains(cu, "unsigned char *out") && contains(cu, "const float *in0"));
    free(cu);
  }

  // === Empty kernel ==================================================
  TEST_BEGIN("render-uop-cuda/empty-root");
  {
    char *cu = render_cuda(/*root=*/0, "k_empty");
    CHECK(cu != NULL);
    CHECK(contains(cu, "extern \"C\" __global__ void k_empty"));
    CHECK(contains(cu, "/* empty kernel */"));
    free(cu);
  }

  // === Reduce (vector sum) ===========================================
  TEST_BEGIN("render-uop-cuda/reduce-sum-scalar-accumulator");
  {
    // STORE(out[0], REDUCE(SUM, in[k], k)).
    u32 dimsIn[1]  = { 64 };
    u32 dimsOut[1] = { 1 };
    Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsIn,  1);
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsOut, 0);
    Term r_k = uop_range(0, KAX_REDUCE, 64);
    Term ld  = uop_index_e(in0, r_k);
    Term red = kernel_reduce(REDUCE_SUM, /*axis=*/0, ld);
    Term zero = uop_const(DT_INT32, 0);
    Term st  = uop_store(out, zero, red);
    char *cu = render_cuda(st, "k_red");
    CHECK(cu != NULL);
    CHECK(contains(cu, "extern \"C\" __global__ void k_red"));
    // Scalar accumulator path: declared accumulator + reduce loop.
    CHECK(contains(cu, "float _acc0 = "));
    free(cu);
  }

  // === 64-input fan-in: every input must be declared ====================
  TEST_BEGIN("render-uop-cuda/64-input-fusion-declares-in63");
  {
    // The renderer's slot table must hold the output + all 64 inputs.
    // When it held 64 slots, the 64th input (instance 64 -> `in63`) was
    // silently dropped from the signature while the body referenced it --
    // nvrtc "identifier in63 is undefined" and a silently-zero output (the
    // Krea DiT modulation fusion on H100).
    u32 dims[1] = { 32 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 0);
    Term r0  = uop_range(0, KAX_LOOP, 32);
    Term acc = 0;
    for (u32 i = 1; i <= 64; i++) {
      Term in = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, i);
      Term ld = uop_index_e(in, r0);
      acc = (acc == 0) ? ld : uop_binary(UOP_ADD, acc, ld);
    }
    Term st = uop_store(out, r0, acc);
    char *cu = render_cuda(st, "k_fan64");
    CHECK(cu != NULL);
    CHECK(contains(cu, "const float *in62"));
    CHECK(contains(cu, "const float *in63"));
    CHECK(contains(cu, "in63["));
    free(cu);
  }

  // === wider fan-in: every input of a 70- and a 100-input fusion =======
  TEST_BEGIN("render-uop-cuda/wide-fusion-declares-every-input");
  {
    // CUDA has no per-kernel buffer cap, so the signature must declare
    // every input the body reads, however many there are.
    u32 widths[2] = { 70, 100 };
    for (u32 w = 0; w < 2; w++) {
      u32 n = widths[w];
      u32 dims[1] = { 32 };
      Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 0);
      Term r0  = uop_range(0, KAX_LOOP, 32);
      Term acc = 0;
      for (u32 i = 1; i <= n; i++) {
        Term in = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, i);
        Term ld = uop_index_e(in, r0);
        acc = (acc == 0) ? ld : uop_binary(UOP_ADD, acc, ld);
      }
      Term st = uop_store(out, r0, acc);
      char *cu = render_cuda(st, "k_fanw");
      CHECK(cu != NULL);
      u32 declared = 0;
      for (u32 i = 0; i < n; i++) {
        declared += declares_input(cu, i);
      }
      CHECK_EQ(declared, n);
      char last[16];
      snprintf(last, sizeof(last), "in%u[", n - 1);
      CHECK(contains(cu, last));
      free(cu);
    }
  }

  // === f32 TC matmul must NOT get a tile-derived __launch_bounds__ ======
  TEST_BEGIN("render-uop-cuda/f32-tc-matmul-no-launch-bounds");
  {
    // A recognized f32 matmul renders the SCALAR body (WMMA fragments need
    // 16-bit A/B) and dispatches FLAT (block 256).  The signature probe
    // must therefore NOT stamp a tile-derived __launch_bounds__ -- a bound
    // below 256 makes every flat launch fail CUDA_ERROR_INVALID_VALUE and
    // silently zeroes the output (the H100 Euler-sampler corruption).
    u32 dA[2] = { 64, 64 };
    u32 dB[2] = { 64, 64 };
    u32 dC[2] = { 64, 64 };
    Term a  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dA, 1);
    Term b  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dB, 2);
    Term cbuf = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dC, 0);
    Term rm = uop_range(0, KAX_LOOP, 64);
    Term rn = uop_range(1, KAX_LOOP, 64);
    Term rk = uop_range(2, KAX_REDUCE, 64);
    // addr(A[m,k]) = m*64 + k; addr(B[k,n]) = k*64 + n; C[m,n] = m*64 + n.
    Term aAddr = uop_int_binary(UOP_IADD,
        uop_int_binary(UOP_IMUL, rm, uop_const(DT_INT32, 64)), rk);
    Term bAddr = uop_int_binary(UOP_IADD,
        uop_int_binary(UOP_IMUL, rk, uop_const(DT_INT32, 64)), rn);
    Term cAddr = uop_int_binary(UOP_IADD,
        uop_int_binary(UOP_IMUL, rm, uop_const(DT_INT32, 64)), rn);
    Term mul = uop_binary(UOP_MUL, uop_index_e(a, aAddr),
                          uop_index_e(b, bAddr));
    Term red = kernel_reduce(REDUCE_SUM, /*axis=*/2, mul);
    Term st  = uop_store(cbuf, cAddr, red);
    Term rec = uop_recognise_tc_parallel(st);
    char *cu = render_cuda(rec, "k_f32mm");
    CHECK(cu != NULL);
    CHECK(contains(cu, "extern \"C\" __global__ void k_f32mm"));
    CHECK(!contains(cu, "__launch_bounds__"));
    free(cu);
  }

  // === bf16 reduce in EXPRESSION context (fused matmul/norm epilogue) ===
  TEST_BEGIN("render-uop-cuda/bf16-reduce-epilogue-no-msl-bfloat");
  {
    // STORE(out[0], ADD(REDUCE(SUM, in0_bf16[k], k), 1.0f)) -- the REDUCE
    // feeds an elementwise expression, so rmu_emit_term's UOP_REDUCE case
    // emits the narrow-float rounding of the f32 accumulator.  On CUDA
    // that rounding must be the float-valued round-trip
    // __bfloat162float(__float2bfloat16(_acc)) -- the raw MSL `(bfloat)`
    // cast was the Krea-on-H100 nvrtc failure ("identifier bfloat is
    // undefined", 177 kernels -> flat-gray gen).
    u32 dimsIn[1]  = { 64 };
    u32 dimsOut[1] = { 1 };
    Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_BF16, 1, dimsIn,  1);
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_BF16, 1, dimsOut, 0);
    Term r_k = uop_range(0, KAX_REDUCE, 64);
    Term ld  = uop_index_e(in0, r_k);
    Term red = kernel_reduce(REDUCE_SUM, /*axis=*/0, ld);
    Term one = uop_const(DT_FP32, 0x3F800000u);
    Term val = uop_binary(UOP_ADD, red, one);
    Term st  = uop_store(out, uop_const(DT_INT32, 0), val);
    char *cu = render_cuda(st, "k_bf16ep");
    CHECK(cu != NULL);
    CHECK(contains(cu, "__bfloat162float(__float2bfloat16(_acc0"));
    CHECK(!contains(cu, "(bfloat)"));
    CHECK(!contains(cu, "(half)("));
    free(cu);
  }

  // === signed integer subtraction =================================
  TEST_BEGIN("render-uop-cuda/isub-is-signed");
  {
    // STORE(out[i], IWHERE(ILT(-1, i-1), 1.0f, 0.0f)).  UOP_ISUB is a
    // SIGNED subtract; RANGE vars are `uint`, so `a0 - 1` at a0==0
    // wraps to ~UINT_MAX and the guard `-1 < (a0-1)` (with -1 promoted
    // to UINT_MAX) is always false on the CUDA target -- nvrtc applies
    // the same unsigned-promotion rule.  The renderer casts each
    // UOP_I* operand to `int` so the comparison is signed-correct.
    u32 dimsOut[1] = { 8 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsOut, 0);
    Term r0  = uop_range(0, KAX_LOOP, 8);
    Term sub = uop_int_binary(UOP_ISUB, r0, uop_const(DT_INT32, 1));
    Term grd = uop_int_binary(UOP_ILT, uop_const(DT_INT32, 0xFFFFFFFFu),
                              sub);
    Term sel = uop_iwhere(grd, uop_const(DT_FP32, 0x3F800000u),
                          uop_const(DT_FP32, 0u));
    Term st  = uop_store(out, r0, sel);
    char *cu = render_cuda(st, "k_isub");
    CHECK(cu != NULL);
    CHECK(contains(cu, "(int)(a0) - (int)(1)"));
    CHECK(contains(cu, "(int)(-1) < "));
    CHECK(!contains(cu, "(a0 - 1)"));
    free(cu);
  }

  // === nested reduce: inner reduce uses outer reduce's axis var =====
  TEST_BEGIN("render-uop-cuda/nested-reduce-axis-dep-nests-loops");
  {
    // out[i] = sum_j(in[i] * sum_k m[j,k]).  The inner REDUCE over k is
    // wrapped in an elementwise MUL inside the outer REDUCE over j; its
    // body m[j,k] indexes by the OUTER reduce's axis var `a1` (j).  The
    // inner reduce's accumulator loop must emit INSIDE the outer loop --
    // a flat hoist references `a1` before its declaration, which nvrtc
    // rejects with `identifier "a1" is undefined`.  This shape underlies
    // scaled-dot-product attention (softmax-over-scores).
    u32 dN_i[1] = { 4 };
    u32 dN_m[2] = { 3, 5 };
    Term out_n = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dN_i, 0);
    Term in_n  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dN_i, 1);
    Term m_n   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dN_m, 2);
    Term ri_n = uop_range(0, KAX_LOOP,   4);
    Term rj_n = uop_range(1, KAX_REDUCE, 3);
    Term rk_n = uop_range(2, KAX_REDUCE, 5);
    Term jk_n = uop_int_binary(
        UOP_IADD,
        uop_int_binary(UOP_IMUL, rj_n, uop_const(DT_INT32, 5)), rk_n);
    Term inner_n = kernel_reduce(REDUCE_SUM, /*axis=*/2,
                              uop_index_e(m_n, jk_n));
    Term body_n  = uop_binary(UOP_MUL, uop_index_e(in_n, ri_n), inner_n);
    Term outer_n = kernel_reduce(REDUCE_SUM, /*axis=*/1, body_n);
    Term st_n    = uop_store(out_n, ri_n, outer_n);
    char *cu = render_cuda(st_n, "k_nested_red");
    CHECK(cu != NULL);
    char *p_a1  = strstr(cu, "for (uint a1 = 0");
    char *p_a2  = strstr(cu, "for (uint a2 = 0");
    char *p_ac2 = strstr(cu, "float _acc2");
    CHECK(p_a1 != NULL);
    CHECK(p_a2 != NULL);
    CHECK(p_ac2 != NULL);
    // Outer loop opens before the inner accumulator is declared, and
    // the inner accumulator is declared before its own loop opens --
    // i.e. the inner reduce is nested inside the outer reduce's loop.
    CHECK(p_a1 < p_ac2);
    CHECK(p_ac2 < p_a2);
    // The inner reduce body references the outer reduce's axis var `a1`,
    // in scope only because the `a2` loop nests inside the `a1` loop.
    CHECK(contains(cu, "_acc2 = _acc2 + in1["));
    char *p_inner_body = strstr(cu, "_acc2 = _acc2 + in1[");
    CHECK(p_inner_body != NULL && strstr(p_inner_body, "a1") != NULL
          && strstr(p_inner_body, "a1") < strstr(p_inner_body, ";"));
    free(cu);

    // UPCAST 4 on i: the lanes share the loops of both reduces, four
    // accumulators each, and a value no lane changes is read once.
    Term st_u = uop_dag_apply_kopt(st_n, (KOpt){ KOP_UPCAST, 0, 4 });
    CHECK(st_u != st_n);
    cu = render_cuda(st_u, "k_nested_red_lanes");
    CHECK(cu != NULL);
    CHECK_EQ(occurrences(cu, "for (uint "), 2);
    CHECK_EQ(occurrences(cu, "float _acc"), 8);
    CHECK_EQ(occurrences(cu, "in1["), 1);
    CHECK_EQ(occurrences(cu, "out["), 4);
    CHECK(contains(cu, "auto _sh"));
    CHECK(!contains(cu, "__auto_type"));
    free(cu);

    // sum_j (j < 2 ? in[i] * sum_k m[j,k] : 0): the inner loop runs only for
    // the j that read it.  A read outside the taken branch keeps it bare, and
    // so does a condition that differs between the lanes.
    Term zero   = uop_const(DT_FP32, 0);
    Term two    = uop_const(DT_INT32, 2);
    Term cond_j = uop_int_binary(UOP_ILT, rj_n, two);
    Term cond_i = uop_int_binary(UOP_ILT, uop_int_binary(UOP_IADD, ri_n, rj_n), two);
    Term gated  = uop_iwhere(cond_j, body_n, zero);
    struct { Term body; int lanes, ifs; } gates[] = {
      { gated,                                 0, 1 },
      { gated,                                 1, 1 },
      { uop_binary(UOP_ADD, gated, inner_n),   0, 0 },
      { uop_iwhere(cond_i, body_n, zero),      0, 1 },
      { uop_iwhere(cond_i, body_n, zero),      1, 0 },
    };
    for (u32 g = 0; g < sizeof(gates) / sizeof(gates[0]); g++) {
      Term st = uop_store(out_n, ri_n, kernel_reduce(REDUCE_SUM, 1, gates[g].body));
      if (gates[g].lanes) {
        st = uop_dag_apply_kopt(st, (KOpt){ KOP_UPCAST, 0, 4 });
      }
      cu = render_cuda(st, "k_gated_red");
      CHECK(cu != NULL);
      CHECK_EQ(occurrences(cu, "    if ("), gates[g].ifs);
      if (gates[g].ifs) {
        char *p_if    = strstr(cu, "    if (");
        char *p_outer = strstr(cu, "for (uint ");
        CHECK(p_outer < p_if && p_if < strstr(p_outer + 1, "for (uint "));
        CHECK_EQ(occurrences(cu, "{"), occurrences(cu, "}"));
      }
      free(cu);
    }
  }

  // === OPT_TC -> WMMA fragments (conforming 16x16x16 matmul) =========
  TEST_BEGIN("render-uop-cuda/tc-matmul-emits-wmma");
  {
    // STORE(C[m*N+n], OPT(REDUCE(MUL(A[m*K+k], B[k*N+n]), SUM, k), TC, 0))
    // M=16, N=16, K=32 -- all multiples of 16 -> WMMA fires.
    // A/B are fp16: on the Volta V100 target WMMA matrix fragments are
    // fp16-only (no tf32), so the tensor-core template is gated to
    // fp16-typed A/B buffers; C accumulates in fp32 (the accumulator
    // fragment dtype, correct on Volta).  An fp32 A/B matmul takes the
    // scalar fallback -- see the next test.
    u32 dimsC[2] = { 16, 16 };
    u32 dimsA[2] = { 16, 32 };
    u32 dimsB[2] = { 32, 16 };
    Term C = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsC, 0);
    Term A = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP16, 2, dimsA, 1);
    Term B = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP16, 2, dimsB, 2);
    Term r_m = uop_range(0, KAX_LOOP, 16);
    Term r_n = uop_range(1, KAX_LOOP, 16);
    Term r_k = uop_range(2, KAX_REDUCE, 32);
    Term k16 = uop_const(DT_INT32, 16);
    Term k32 = uop_const(DT_INT32, 32);
    Term addrA = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k32), r_k);
    Term ldA   = uop_index_e(A, addrA);
    Term addrB = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_k, k16), r_n);
    Term ldB   = uop_index_e(B, addrB);
    Term mul   = uop_binary(UOP_MUL, ldA, ldB);
    Term red   = kernel_reduce(REDUCE_SUM, /*axis=*/2, mul);
    // BARE matmul (no pre-installed OPT(_, TC, 0)): mirrors the real
    // lifted store_root.  cg_render_uop_kernel_cuda_root applies
    // uop_recognise_tc_parallel itself (stamping M/N GLOBAL + wrapping
    // the REDUCE), which a pre-wrapped root would suppress (the
    // already-TC value is not re-classified as a bare matmul).
    Term addrC = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k16), r_n);
    Term st    = uop_store(C, addrC, red);
    char *cu = render_cuda(st, "k_gemm");
    CHECK(cu != NULL);
    // WMMA headers emitted because the DAG carries a TC annotation.
    CHECK(contains(cu, "#include <mma.h>"));
    CHECK(contains(cu, "#include <cuda_fp16.h>"));
    CHECK(contains(cu, "using namespace nvcuda;"));
    // The CUDA renderer applies uop_recognise_tc_parallel, stamping M/N
    // GLOBAL, so the shared-staged register-blocked tiled WMMA emit fires
    // (the 16x16x16 minimum tile here: lm=ln=rm=rn=1, KB=32).
    CHECK(contains(cu, "/* TC WMMA matmul (nvcuda::wmma 16x16x16) -- tiled */"));
    CHECK(contains(cu, "/* TC WMMA tiled matmul"));
    CHECK(contains(cu, "wmma::fragment<wmma::matrix_a, 16, 16, 16, half, wmma::row_major>"));
    CHECK(contains(cu, "wmma::fragment<wmma::matrix_b, 16, 16, 16, half, wmma::row_major>"));
    CHECK(contains(cu, "wmma::fragment<wmma::accumulator, 16, 16, 16, float> _acc"));
    CHECK(contains(cu, "wmma::fill_fragment(_acc"));
    CHECK(contains(cu, "wmma::load_matrix_sync(_af[0]"));
    CHECK(contains(cu, "wmma::load_matrix_sync(_bf[0]"));
    CHECK(contains(cu, "wmma::mma_sync(_acc[0], _af[0], _bf[0], _acc[0])"));
    // f32 output -> store_matrix_sync directly to C.
    CHECK(contains(cu, "wmma::store_matrix_sync(&out"));
    // Shared staging tiles + barriers; tile decoded from the block index.
    CHECK(contains(cu, "__shared__ half _Asm"));
    CHECK(contains(cu, "__shared__ half _Bsm"));
    CHECK(contains(cu, "__syncthreads();"));
    CHECK(contains(cu, "uint _tm = (tg / "));
    // Single-buffered: K-block loop over _k0 stepping by KB=32.
    CHECK(contains(cu, "_k0 += 32u"));
    // Inner K-subtile loop steps by 16 (the WMMA K-tile).
    CHECK(contains(cu, "_kk += 16u"));
    // Not the Metal simdgroup_matrix template.
    CHECK(!contains(cu, "simdgroup_matrix"));
    free(cu);
  }

  // === The declared block is the launched one ========================
  // cuLaunchKernel refuses a block past __launch_bounds__, so the renderer and
  // cuda_launch_shape take one decision (rmu_cuda_tc_tile).
  TEST_BEGIN("render-uop-cuda/tiled-matmul-declares-the-block-it-launches");
  {
    static struct { u32 dt_ab, dt_c, m, n, k; int a_trans, tiled; } const cases[] = {
      { DT_FP16, DT_FP32,  32,  32,  32, 0, 1 },
      { DT_FP16, DT_FP16,  64,  64,  64, 0, 1 },
      { DT_FP16, DT_FP16, 128, 256,  64, 0, 1 },
      { DT_FP16, DT_FP16,  64,  64,  64, 1, 0 },   // transposed A: one warp a tile
      { DT_BF16, DT_BF16,  64,  64,  64, 0, 0 },   // no device here, so no bf16 WMMA
      { DT_FP32, DT_FP32,  64,  64,  64, 0, 0 },
      { DT_FP16, DT_FP16,  24,  64,  64, 0, 0 },
    };
    for (u32 i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
      Term      st   = matmul(cases[i].dt_ab, cases[i].dt_c, cases[i].m, cases[i].n, cases[i].k,
                              cases[i].a_trans);
      RmuTcTile tile = {0};
      u32       m = 0, n = 0;
      int       tiled = rmu_cuda_tc_tile(uop_recognise_tc_parallel(st), &tile, &m, &n);
      CHECK_EQ(tiled, cases[i].tiled);
      char *cu = render_cuda(st, "k_mm");
      CHECK_EQ(contains(cu, "-- tiled */"), tiled);
      if (tiled) {
        char bounds[48];
        snprintf(bounds, sizeof(bounds), "__launch_bounds__(%u)", tile.local_m * tile.local_n * 32u);
        CHECK(contains(cu, bounds));
        CHECK_EQ(m, cases[i].m);
        CHECK_EQ(n, cases[i].n);
        CHECK_EQ(m % (tile.local_m * tile.rm * 16u), 0);
        CHECK_EQ(n % (tile.local_n * tile.rn * 16u), 0);
      } else {
        CHECK(!contains(cu, "__launch_bounds__"));
      }
      free(cu);
    }
  }

  // === A LOCAL split launches a block per remaining output ============
  TEST_BEGIN("render-uop-cuda/global-axes-count-as-blocks");
  {
    // out[g*8+l] = in[g*8+l]: the autotuner stamps the outer axis KAX_GLOBAL
    // (kernel_apply_tune_candidate), and 16 blocks of 8 threads cover 128.
    u32  dims[1] = { 128 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 0);
    Term in  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 1);
    u32  outer[2] = { KAX_LOOP, KAX_GLOBAL };
    for (u32 i = 0; i < 2; i++) {
      Term at = uop_int_binary(UOP_IADD,
                               uop_int_binary(UOP_IMUL, uop_range(0, outer[i], 16), uop_const(DT_INT32, 8)),
                               uop_range(1, KAX_LOCAL, 8));
      KernelEntry ke = {0};
      ke.cached_lift.store_root = uop_store(out, at, uop_unary(UOP_NEG, uop_index_e(in, at)));
      u32 groups = 0, threads = 0;
      CHECK(cg_dag_has_opt_axes(&ke));
      CHECK_EQ(cg_dag_launch_shape(&ke, 1024, &groups, &threads), 1);
      CHECK_EQ(groups, 16);
      CHECK_EQ(threads, 8);
    }
  }

  // === A bit cast keeps the bits of the stored type ===================
  TEST_BEGIN("render-uop-cuda/bitcast-goes-through-the-stored-type");
  {
    static struct { u32 src, dst; char const *want; } const cases[] = {
      { DT_UINT16, DT_FP16,    "__half2float(thvm_bitcast<__half>((unsigned short)(" },
      { DT_FP16,   DT_UINT16,  "(thvm_bitcast<unsigned short>((__half)(" },
      { DT_UINT16, DT_BF16,    "__bfloat162float(thvm_bitcast<__nv_bfloat16>((unsigned short)(" },
      { DT_FP32,   DT_INT32,   "(thvm_bitcast<int>((float)(" },
      { DT_UINT8,  DT_FP8E4M3, "thvm_fp8e4m3_decode(thvm_bitcast<unsigned char>((unsigned char)(" },
      { DT_FP8E5M2, DT_UINT8,  "(thvm_bitcast<unsigned char>(thvm_fp8e5m2_encode(" },
    };
    u32 dims[1] = { 8 };
    for (u32 i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
      Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, cases[i].dst, 1, dims, 0);
      Term in  = uop_buffer_inst(UOP_SCOPE_GLOBAL, cases[i].src, 1, dims, 1);
      Term r   = uop_range(0, KAX_LOOP, 8);
      char *cu = render_cuda(uop_store(out, r, uop_bitcast(uop_index_e(in, r), cases[i].dst)), "k_bits");
      CHECK(contains(cu, cases[i].want));
      if (!contains(cu, cases[i].want)) {
        fprintf(stderr, "  want %s in\n%s\n", cases[i].want, cu);
      }
      free(cu);
    }
  }

  // === sqrt of an integer =============================================
  TEST_BEGIN("render-uop-cuda/int-sqrt-takes-a-float");
  {
    u32  dims[1] = { 8 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_INT32, 1, dims, 0);
    Term in  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_INT32, 1, dims, 1);
    Term r   = uop_range(0, KAX_LOOP, 8);
    char *cu = render_cuda(uop_store(out, r, uop_unary(UOP_SQRT, uop_index_e(in, r))), "k_isqrt");
    CHECK(contains(cu, "sqrt((float)(in0[a0]))"));
    free(cu);
  }

  // === OPT_TC fallback -> scalar accumulator (non-16 shape) ==========
  TEST_BEGIN("render-uop-cuda/tc-non-16-multiple-falls-back-to-scalar");
  {
    // K=24 is a multiple of 8 (so rmu_detect_matmul_tc fires) but NOT
    // of 16 -> WMMA declines, scalar accumulator path emits instead.
    u32 dimsC[2] = { 16, 16 };
    u32 dimsA[2] = { 16, 24 };
    u32 dimsB[2] = { 24, 16 };
    Term C = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsC, 0);
    Term A = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsA, 1);
    Term B = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsB, 2);
    Term r_m = uop_range(0, KAX_LOOP, 16);
    Term r_n = uop_range(1, KAX_LOOP, 16);
    Term r_k = uop_range(2, KAX_REDUCE, 24);
    Term k16 = uop_const(DT_INT32, 16);
    Term k24 = uop_const(DT_INT32, 24);
    Term addrA = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k24), r_k);
    Term ldA   = uop_index_e(A, addrA);
    Term addrB = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_k, k16), r_n);
    Term ldB   = uop_index_e(B, addrB);
    Term mul   = uop_binary(UOP_MUL, ldA, ldB);
    Term red   = kernel_reduce(REDUCE_SUM, /*axis=*/2, mul);
    Term addrC = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k16), r_n);
    Term st    = uop_store(C, addrC, red);  /* bare matmul */
    char *cu = render_cuda(st, "k_gemm_fb");
    CHECK(cu != NULL);
    // WMMA declined -> the TC-tile-mismatch fallback marker + scalar
    // accumulator, exactly as the Metal path falls back from
    // simdgroup_matrix on a non-conforming shape.
    CHECK(contains(cu, "/* TC tile mismatch"));
    CHECK(!contains(cu, "wmma::"));
    CHECK(contains(cu, "float _acc2 = "));
    free(cu);
  }

  // === OPT_TC fp32 buffers -> scalar fallback (Volta WMMA is fp16) ===
  TEST_BEGIN("render-uop-cuda/tc-fp32-buffers-fall-back-to-scalar");
  {
    // Conforming 16x16x16 shape, but A/B are fp32.  On the Volta V100
    // target WMMA matrix fragments are fp16-only -- so even a clean
    // 16-multiple shape declines the tensor-core template when the
    // source buffers are fp32, and the scalar accumulator emits.
    u32 dimsC[2] = { 16, 16 };
    u32 dimsA[2] = { 16, 32 };
    u32 dimsB[2] = { 32, 16 };
    Term C = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsC, 0);
    Term A = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsA, 1);
    Term B = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dimsB, 2);
    Term r_m = uop_range(0, KAX_LOOP, 16);
    Term r_n = uop_range(1, KAX_LOOP, 16);
    Term r_k = uop_range(2, KAX_REDUCE, 32);
    Term k16 = uop_const(DT_INT32, 16);
    Term k32 = uop_const(DT_INT32, 32);
    Term addrA = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k32), r_k);
    Term ldA   = uop_index_e(A, addrA);
    Term addrB = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_k, k16), r_n);
    Term ldB   = uop_index_e(B, addrB);
    Term mul   = uop_binary(UOP_MUL, ldA, ldB);
    Term red   = kernel_reduce(REDUCE_SUM, /*axis=*/2, mul);
    Term addrC = uop_int_binary(UOP_IADD,
                                uop_int_binary(UOP_IMUL, r_m, k16), r_n);
    Term st    = uop_store(C, addrC, red);  /* bare matmul */
    char *cu = render_cuda(st, "k_gemm_fp32");
    CHECK(cu != NULL);
    CHECK(contains(cu, "/* TC tile mismatch"));
    CHECK(!contains(cu, "wmma::"));
    CHECK(contains(cu, "float _acc2 = "));
    free(cu);
  }

  // === bitcast -> __uint_as_float (CUDA, not Metal as_type) ==========
  TEST_BEGIN("render-uop-cuda/fp32-const-emits-uint-as-float");
  {
    // STORE(out[r], ADD(in0[r], 1.0f)) -- the 1.0f const renders as a
    // bit-exact bitcast.  CUDA spells it __uint_as_float (Metal uses
    // as_type<float>, nvrtc has neither as_type nor that spelling).
    u32 dims[1] = { 8 };
    Term out = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 0);
    Term in0 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 1);
    Term r0  = uop_range(0, KAX_LOOP, 8);
    Term ld  = uop_index_e(in0, r0);
    Term one = uop_const(DT_FP32, 0x3F800000u);
    Term add = uop_binary(UOP_ADD, ld, one);
    Term st  = uop_store(out, r0, add);
    char *cu = render_cuda(st, "k_bc");
    CHECK(cu != NULL);
    CHECK(contains(cu, "__uint_as_float(0x3f800000u)"));
    CHECK(!contains(cu, "as_type<float>"));
    free(cu);
  }

  thvm_free();
  TEST_REPORT();
}
