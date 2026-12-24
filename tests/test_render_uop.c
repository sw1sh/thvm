// test_render_uop.c - Phase F0: UOp DAG renderer skeleton.
//
// Validates the renderer-rewrite seam.  Walks UOp DAG rooted at a
// UOP_STORE / UOP_AFTER chain and emits pseudo-MSL with the right
// kernel signature, address expressions, and barrier insertion.
// Replaces test_tile_render_msl when Phase G deletes TileUop[].

#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"
#include <dlfcn.h>

static int contains(const char *haystack, const char *needle) {
  return strstr(haystack, needle) != NULL;
}

// Write `msl` to a temp file and run `xcrun metal -x metal -c`; returns
// 0 if it compiled (or xcrun unavailable -- skip rather than fail).
static int xcrun_metal_available(void) {
  return system("xcrun -f metal >/dev/null 2>&1") == 0;
}
static int compile_msl_xcrun(const char *msl) {
  char path[] = "/tmp/thvm_render_uop_msl_XXXXXX";
  int fd = mkstemp(path);
  if (fd < 0) return -1;
  FILE *f = fdopen(fd, "w");
  if (f == NULL) { close(fd); unlink(path); return -1; }
  fputs(msl, f);
  fclose(f);
  char cmd[512];
  snprintf(cmd, sizeof(cmd),
           "xcrun metal -x metal -c %s -o /dev/null 2>/dev/null", path);
  int rc = system(cmd);
  unlink(path);
  return rc == 0 ? 0 : 1;
}

typedef void (*CKernel)(void *, const void *const *, unsigned, const unsigned *, const unsigned *);

// `src` compiled and loaded, its kernel `name`; NULL on failure.
static CKernel c_kernel_of(char const *src, char const *name) {
  char const *tmpdir = getenv("TMPDIR");
  char src_path[512], so_path[600], cmd[1400];
  snprintf(src_path, sizeof(src_path), "%s/thvm_ck_XXXXXX.c",
           (tmpdir != NULL && tmpdir[0] != '\0') ? tmpdir : "/tmp");
  int fd = mkstemps(src_path, 2);
  if (fd < 0) return NULL;
  FILE *cf = fdopen(fd, "w");
  fputs(src, cf);
  fclose(cf);
  snprintf(so_path, sizeof(so_path), "%s.so", src_path);
  snprintf(cmd, sizeof(cmd), "%s -O1 -ffp-contract=off -fPIC -shared -o '%s' '%s' 2>&1", cpu_cc(),
           so_path, src_path);
  void *h = system(cmd) == 0 ? dlopen(so_path, RTLD_NOW | RTLD_LOCAL) : NULL;
  unlink(src_path);
  unlink(so_path);
  return h != NULL ? (CKernel)dlsym(h, name) : NULL;
}

static u32 count_of(char const *s, char const *what) {
  u32 n = 0;
  for (char const *p = s; (p = strstr(p, what)) != NULL; p++) n++;
  return n;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("render-uop/empty-root-prints-empty");
  char buf[2048];
  FILE *fp = fmemopen(buf, sizeof(buf), "w");
  CHECK(fp != NULL);
  u32 dims[1] = { 32 };
  Term out = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims);
  cg_render_uop_kernel(/*root=*/0, "k0", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buf, "/* empty kernel */"));
  CHECK(contains(buf, "kernel void k0"));

  TEST_BEGIN("render-uop/const-fill-store");
  // Build STORE(out, RANGE(0, LOOP, 32), CONST(1.0f)).
  Term r       = uop_range(0, 0 /*LOOP*/, 32);
  Term one     = uop_const(DT_FP32, 0x3F800000u);
  Term st      = uop_store(out, r, one);
  char buf2[2048];
  fp = fmemopen(buf2, sizeof(buf2), "w");
  cg_render_uop_kernel(st, "fill", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buf2, "#include <metal_stdlib>"));
  CHECK(contains(buf2, "kernel void fill"));
  CHECK(contains(buf2, "device float *out"));
  CHECK(contains(buf2, "[[ buffer(0) ]]"));
  CHECK(contains(buf2, "thread_position_in_grid"));
  // 1.0f bit-pattern = 0x3f800000; rendered as as_type bitcast.
  CHECK(contains(buf2, "= as_type<float>(0x3f800000u);"));
  CHECK(contains(buf2, "[a0]"));            // RANGE addr

  TEST_BEGIN("render-uop/multi-input-signature");
  // Output + 2 inputs.  Use distinct shapes so each hash-cons to a
  // unique heap loc (otherwise output and in0 can collide on (scope,
  // dtype, ndim, dims) and confuse the buffer-name map).
  u32 dims_in0[1] = { 64 };
  u32 dims_in1[1] = { 128 };
  Term in0 = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims_in0);
  Term in1 = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP16, 1, dims_in1);
  Term in_bufs[2] = { in0, in1 };
  Term load0 = uop_index_e(in0, r);
  Term st_load = uop_store(out, r, load0);
  char buf3[2048];
  fp = fmemopen(buf3, sizeof(buf3), "w");
  cg_render_uop_kernel(st_load, "copy", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(buf3, "device const float *in0"));
  CHECK(contains(buf3, "[[ buffer(1) ]]"));
  CHECK(contains(buf3, "device const half *in1"));
  CHECK(contains(buf3, "[[ buffer(2) ]]"));

  TEST_BEGIN("render-uop/index-arithmetic-emits");
  // STORE(out, RANGE(0)*2 + RANGE(1), value).  Tests the symbolic
  // int expression emitter (UOP_IADD, UOP_IMUL).
  Term r0   = uop_range(0, 0, 8);
  Term r1   = uop_range(1, 0, 4);
  Term k2   = uop_const(DT_INT32, 2);
  Term mul  = uop_int_binary(UOP_IMUL, r0, k2);
  Term addr = uop_int_binary(UOP_IADD, mul, r1);
  Term st_idx = uop_store(out, addr, one);
  char buf4[2048];
  fp = fmemopen(buf4, sizeof(buf4), "w");
  cg_render_uop_kernel(st_idx, "k_idx", out, NULL, 0, fp);
  fclose(fp);
  // Integer arithmetic is emitted signed: each UOP_I* operand is cast
  // to `int` so a UOP_ISUB result is signed-correct (see the signed-
  // ISUB fix in render_uop.c's UOP_I* emission).
  CHECK(contains(buf4, "(int)(a0) * (int)(2)"));
  CHECK(contains(buf4, " + (int)(a1)"));

  TEST_BEGIN("render-uop/after-chain-emits-barrier-on-local-store");
  // LOCAL store followed by GLOBAL store -> barrier between.
  u32 lc_dims[1] = { 32 };
  Term lc      = uop_buffer(UOP_SCOPE_LOCAL,  DT_FP32, 1, lc_dims);
  Term lc_st   = uop_store(lc, r, one);
  Term gl_load = uop_index_e(lc, r);
  Term gl_st   = uop_store(out, r, gl_load);
  Term ord     = uop_after(gl_st, lc_st);
  char buf5[2048];
  fp = fmemopen(buf5, sizeof(buf5), "w");
  cg_render_uop_kernel(ord, "k_red", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buf5, "threadgroup_barrier"));
  CHECK(contains(buf5, "mem_flags::mem_threadgroup"));

  TEST_BEGIN("render-uop/iwhere-emits-ternary");
  // STORE(out, RANGE(0), IWHERE(RANGE(0) < 4, CONST(1.0), CONST(0.0))).
  Term k4   = uop_const(DT_INT32, 4);
  Term cond = uop_int_binary(UOP_ILT, r, k4);
  Term zero = uop_const(DT_FP32, 0u);
  Term sel  = uop_iwhere(cond, one, zero);
  Term st_w = uop_store(out, r, sel);
  char buf6[2048];
  fp = fmemopen(buf6, sizeof(buf6), "w");
  cg_render_uop_kernel(st_w, "k_w", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buf6, " ? "));
  CHECK(contains(buf6, " : "));
  // ILT is a signed comparison: `(int)(a0) < (int)(4)`.
  CHECK(contains(buf6, "(int)(a0) < (int)(4)"));

  TEST_BEGIN("render-uop/isub-is-signed");
  // STORE(out, RANGE(0), IWHERE(ILT(-1, RANGE(0)-1), ..., 0)).
  // UOP_ISUB is a SIGNED subtract (thvm.h).  RANGE vars are declared
  // `uint`, so `a0 - 1` at a0==0 wraps to ~UINT_MAX in unsigned space;
  // a guard `-1 < (a0-1)` then promotes -1 to UINT_MAX and is always
  // false -- masking every element that should be live.  The renderer
  // must emit the integer expression signed: each UOP_I* operand is cast,
  // here to `long`, as a descending index computes on Metal
  // (rmu_index_descends), so `-1 < (a0-1)` is a true signed comparison.
  {
    Term r_s   = uop_range(0, 0 /*LOOP*/, 8);
    Term km1   = uop_const(DT_INT32, 1);
    Term sub_s = uop_int_binary(UOP_ISUB, r_s, km1);          // a0 - 1
    Term neg1  = uop_const(DT_INT32, 0xFFFFFFFFu);            // -1
    Term grd   = uop_int_binary(UOP_ILT, neg1, sub_s);        // -1 < a0-1
    Term zerof = uop_const(DT_FP32, 0u);
    Term selv  = uop_iwhere(grd, one, zerof);
    Term st_s  = uop_store(out, r_s, selv);
    char bufs[2048];
    fp = fmemopen(bufs, sizeof(bufs), "w");
    cg_render_uop_kernel(st_s, "k_isub", out, NULL, 0, fp);
    fclose(fp);
    CHECK(contains(bufs, "(long)(a0) - (long)(1)"));
    // The -1 literal compares signed, not promoted to UINT_MAX.
    CHECK(contains(bufs, "(long)(-1) < "));
    // No bare unsigned `a0 - 1` (the wraparound-prone form).
    CHECK(!contains(bufs, "(a0 - 1)"));
  }

  TEST_BEGIN("render-uop/dtype-mapping-fp16-half");
  Term out16 = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP16, 1, dims);
  Term st16  = uop_store(out16, r, one);
  char buf7[2048];
  fp = fmemopen(buf7, sizeof(buf7), "w");
  cg_render_uop_kernel(st16, "k_h", out16, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buf7, "device half *out"));

  TEST_BEGIN("render-uop/elementwise-add-mul");
  // STORE(out, addr, ADD(LOAD(in0, addr), MUL(LOAD(in1, addr), CONST(2)))).
  Term ld0_ew = uop_index_e(in0, r);
  Term load1 = uop_index_e(in1, r);
  Term two   = uop_const(DT_FP32, 0x40000000u); // 2.0f
  Term mul_v = uop_binary(UOP_MUL, load1, two);
  Term sum_v = uop_binary(UOP_ADD, ld0_ew, mul_v);
  Term st_ew = uop_store(out, r, sum_v);
  char buf8[2048];
  fp = fmemopen(buf8, sizeof(buf8), "w");
  cg_render_uop_kernel(st_ew, "k_ew", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(buf8, " + ("));
  CHECK(contains(buf8, " * as_type<float>(0x40000000u)"));

  TEST_BEGIN("render-uop/unary-neg-recip-sqrt");
  Term load_a = uop_index_e(in0, r);
  Term neg_v  = uop_unary(UOP_NEG,   load_a);
  Term rec_v  = uop_unary(UOP_RECIP, load_a);
  Term sq_v   = uop_unary(UOP_SQRT,  load_a);
  Term sum1   = uop_binary(UOP_ADD, neg_v, rec_v);
  Term sum2   = uop_binary(UOP_ADD, sum1, sq_v);
  Term st_un  = uop_store(out, r, sum2);
  char buf9[2048];
  fp = fmemopen(buf9, sizeof(buf9), "w");
  cg_render_uop_kernel(st_un, "k_un", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(buf9, "(-in0"));        // NEG
  CHECK(contains(buf9, "(1.0f/in0"));    // RECIP
  CHECK(contains(buf9, "sqrt(in0"));     // SQRT builtin

  TEST_BEGIN("render-uop/exp2-log2-builtins");
  Term ex_v  = uop_unary(UOP_EXP2, load_a);
  Term lg_v  = uop_unary(UOP_LOG2, load_a);
  Term elw   = uop_binary(UOP_ADD, ex_v, lg_v);
  Term st_el = uop_store(out, r, elw);
  char buf10[2048];
  fp = fmemopen(buf10, sizeof(buf10), "w");
  cg_render_uop_kernel(st_el, "k_el", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(buf10, "exp2(in0"));
  CHECK(contains(buf10, "log2(in0"));

  TEST_BEGIN("render-uop/single-output-axis-decoded-from-tid");
  // Single-axis kernel: STORE(out, RANGE(0), CONST).  Output axes are
  // promoted to parallel grid axes -- emit `uint a0 = tid;` plus the
  // `if (tid >= N) return;` bounds guard, NOT a serial for-loop.
  Term r1ax    = uop_range(0, 0, 32);
  Term st_1ax  = uop_store(out, r1ax, one);
  char bufrw1[2048];
  fp = fmemopen(bufrw1, sizeof(bufrw1), "w");
  cg_render_uop_kernel(st_1ax, "k_1ax", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufrw1, "if (tid >= 32u) return;"));
  CHECK(contains(bufrw1, "uint a0 = tid;"));
  CHECK(!contains(bufrw1, "for (uint a0 ="));

  TEST_BEGIN("render-uop/two-output-axes-flat-tid-decode");
  // STORE(out, RANGE(0)*8 + RANGE(1), CONST): both output axes become
  // parallel grid axes decoded from the flat tid -- a0 = (tid/8)%4,
  // a1 = tid%8 -- not nested for-loops.
  Term r2_0 = uop_range(0, 0, 4);
  Term r2_1 = uop_range(1, 0, 8);
  Term k8   = uop_const(DT_INT32, 8);
  Term mul2 = uop_int_binary(UOP_IMUL, r2_0, k8);
  Term add2 = uop_int_binary(UOP_IADD, mul2, r2_1);
  Term st_2 = uop_store(out, add2, one);
  char bufrw2[2048];
  fp = fmemopen(bufrw2, sizeof(bufrw2), "w");
  cg_render_uop_kernel(st_2, "k_2ax", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufrw2, "if (tid >= 32u) return;"));
  CHECK(contains(bufrw2, "uint a0 = (tid / 8u) % 4u;"));
  CHECK(contains(bufrw2, "uint a1 = tid % 8u;"));
  CHECK(!contains(bufrw2, "for (uint a0 ="));
  CHECK(!contains(bufrw2, "for (uint a1 ="));

  TEST_BEGIN("render-uop/unroll-pragma-on-opt-annotated-range");
  // STORE(out, OPT(RANGE(0, REDUCE, 16), UNROLL, 4), CONST) emits
  // `#pragma unroll(4)` above the corresponding for-loop.
  Term r_un  = uop_range(0, 1 /*REDUCE*/, 16);
  Term r_op  = uop_opt(r_un, UOP_OPT_UNROLL, 4);
  Term st_un_loop = uop_store(out, r_op, one);
  char bufun[2048];
  fp = fmemopen(bufun, sizeof(bufun), "w");
  cg_render_uop_kernel(st_un_loop, "k_unroll", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufun, "#pragma unroll(4)"));
  CHECK(contains(bufun, "for (uint a0 = 0; a0 < 16"));

  TEST_BEGIN("render-uop/unroll-pragma-zero-factor-bare-pragma");
  // factor=0 emits bare `#pragma unroll` (full unroll).
  Term r_un2 = uop_range(1, 0 /*LOOP*/, 8);
  Term r_op2 = uop_opt(r_un2, UOP_OPT_UNROLL, 0);
  Term st_un2 = uop_store(out, r_op2, one);
  char bufun2[2048];
  fp = fmemopen(bufun2, sizeof(bufun2), "w");
  cg_render_uop_kernel(st_un2, "k_unroll0", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufun2, "#pragma unroll\n"));

  TEST_BEGIN("render-uop/local-bind-via-opt-emits-tt");
  // OPT(RANGE(LOOP, 64), LOCAL, 0) -> `uint a0 = tt;` (no for-loop).
  Term r_lc  = uop_range(0, 0 /*LOOP*/, 64);
  Term lc_op = uop_opt(r_lc, UOP_OPT_LOCAL, 0);
  Term st_lc = uop_store(out, lc_op, one);
  char buflc[2048];
  fp = fmemopen(buflc, sizeof(buflc), "w");
  cg_render_uop_kernel(st_lc, "k_local", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(buflc, "uint a0 = tt"));
  // No for-loop wrapping the local-bound axis.
  CHECK(!contains(buflc, "for (uint a0 ="));

  TEST_BEGIN("render-uop/upcast-emits-pragma-unroll");
  Term r_uc  = uop_range(1, 0 /*LOOP*/, 4);
  Term uc_op = uop_opt(r_uc, UOP_OPT_UPCAST, 4);
  Term st_uc = uop_store(out, uc_op, one);
  char bufuc[2048];
  fp = fmemopen(bufuc, sizeof(bufuc), "w");
  cg_render_uop_kernel(st_uc, "k_upcast", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufuc, "#pragma unroll(4)"));
  CHECK(contains(bufuc, "for (uint a1 = 0; a1 < 4"));

  TEST_BEGIN("render-uop/reduce-sum-as-store-value");
  // STORE(out, RANGE(0), REDUCE(LOAD(in0, RANGE(1)), SUM, axis=1))
  // Output axis 0 wraps a SUM reduction over axis 1.  Renderer hoists
  // an accumulator outside the reduce loop, references it in the store.
  Term r_out = uop_range(0, 0 /*LOOP*/, 32);
  Term r_red_ax = uop_range(1, 1 /*REDUCE*/, 16);
  Term ld_red_in = uop_index_e(in0, r_red_ax);
  Term red_sum  = kernel_reduce(REDUCE_SUM, /*axis=*/1, ld_red_in);
  Term st_red_sum = uop_store(out, r_out, red_sum);
  char bufrs[2048];
  fp = fmemopen(bufrs, sizeof(bufrs), "w");
  cg_render_uop_kernel(st_red_sum, "k_sum", out, in_bufs, 2, fp);
  fclose(fp);
  // Output axis 0 is a parallel grid axis (`uint a0 = tid;`); the
  // reduce axis 1 stays a serial in-thread loop with the accumulator.
  CHECK(contains(bufrs, "uint a0 = tid;"));
  CHECK(!contains(bufrs, "for (uint a0 ="));
  CHECK(contains(bufrs, "float _acc1 = 0.0f"));
  // Small reduce extent (16 <= RMU_REDUCE_UNROLL_MAX) -> default
  // `#pragma unroll(16)` above the reduce for-loop so the MSL
  // compiler straight-lines the contraction MADs.
  CHECK(contains(bufrs, "#pragma unroll(16)"));
  CHECK(contains(bufrs, "for (uint a1 = 0; a1 < 16"));
  CHECK(contains(bufrs, "_acc1 = _acc1 + in0"));
  CHECK(contains(bufrs, "] = _acc1;"));

  TEST_BEGIN("render-uop/fused-reduce-unrolls-as-a-bare-one");
  // Sum over 32 x 5 x 5: the innermost axis unrolls (5 <= 16, 5 * 5 is not),
  // stored as it is or with a bias added.
  Term r_ch   = uop_range(5, 1 /*REDUCE*/, 32);
  Term r_ky   = uop_range(6, 1 /*REDUCE*/, 5);
  Term r_kx   = uop_range(7, 1 /*REDUCE*/, 5);
  Term k5     = uop_const(DT_INT32, 5);
  Term a_win  = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL,
                  uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, r_ch, k5), r_ky), k5), r_kx);
  Term win    = uop_reduce_ranges(REDUCE_SUM, 3, (Term[]){r_ch, r_ky, r_kx},
                                  uop_index_e(in0, a_win));
  Term forms[] = { win, uop_binary(UOP_ADD, win, uop_index_e(in1, r_out)) };
  for (u32 i = 0; i < 2; i++) {
    char bufw[4096];
    fp = fmemopen(bufw, sizeof(bufw), "w");
    cg_render_uop_kernel(uop_store(out, r_out, forms[i]), "k_win", out, in_bufs, 2, fp);
    fclose(fp);
    char *first = strstr(bufw, "#pragma unroll");
    CHECK(first != NULL && strncmp(first, "#pragma unroll(5)\n", 18) == 0);
    CHECK(first != NULL && strstr(first + 1, "#pragma unroll") == NULL);
    CHECK(first != NULL && strstr(first, "for (uint a7 = 0; a7 < 5") != NULL);
    CHECK(first != NULL && strstr(first, "for (uint a6 = 0; a6 < 5") == NULL);
  }

  TEST_BEGIN("render-uop/upcast-composes-with-promoted-output-axes");
  // matmul-shaped reduce STORE(C, m*N+n, REDUCE(MUL(A,B), SUM, k))
  // with KOP_UPCAST applied to the N output axis (factor 4).  After
  // the DAG split the axes are: M (KAX_LOOP), N_outer (KAX_LOOP),
  // N_inner (KAX_UPCAST, wrapped in OPT), K (KAX_REDUCE).  The
  // renderer's parallel-accumulator path must (a) promote M + N_outer
  // to a flat `tid` decode, (b) declare F=4 parallel `_acc3_0.._3` so
  // each UPCAST'd N-element gets its own register, (c) open ONE
  // K-loop (NOT four), (d) emit four MAD statements with the UPCAST'd
  // RANGE substituted by the literals 0..3 -- so the K-iter's shared
  // B[k*N+n_outer] load amortises across all 4 accumulators (classic
  // tinygrad expander.py + devectorizer.py:reduce_to_acc register-
  // blocking semantics).
  {
    u32 dC_uc[2] = { 32, 64 };
    u32 dA_uc[2] = { 32, 8  };
    u32 dB_uc[2] = { 8,  64 };
    Term C_uc = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dC_uc);
    Term A_uc = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dA_uc);
    Term B_uc = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dB_uc);
    Term in_uc[2] = { A_uc, B_uc };
    Term rm  = uop_range(0, 0 /*LOOP*/,   32);
    Term rn  = uop_range(1, 0 /*LOOP*/,   64);
    Term rk  = uop_range(2, 1 /*REDUCE*/, 8);
    Term k8  = uop_const(DT_INT32, 8);
    Term k64 = uop_const(DT_INT32, 64);
    Term aA  = uop_index_e(A_uc, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rm, k8), rk));
    Term aB  = uop_index_e(B_uc, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rk, k64), rn));
    Term mm  = uop_binary(UOP_MUL, aA, aB);
    Term rd  = kernel_reduce(REDUCE_SUM, /*axis=*/2, mm);
    Term aC  = uop_int_binary(UOP_IADD,
                              uop_int_binary(UOP_IMUL, rm, k64), rn);
    Term st_uc = uop_store(C_uc, aC, rd);
    KOpt up = { KOP_UPCAST, 1 /*N axis*/, 4 };
    Term st_uc2 = uop_dag_apply_kopt(st_uc, up);
    CHECK(st_uc2 != 0 && st_uc2 != st_uc);
    char bufmu[4096];
    fp = fmemopen(bufmu, sizeof(bufmu), "w");
    cg_render_uop_kernel(st_uc2, "k_mm_up", C_uc, in_uc, 2, fp);
    fclose(fp);
    // M + N_outer promoted to a flat tid decode (total = 32*16 = 512).
    CHECK(contains(bufmu, "if (tid >= 512u) return;"));
    CHECK(contains(bufmu, "uint a0 = (tid / 16u) % 32u;"));
    CHECK(contains(bufmu, "uint a1 = tid % 16u;"));
    // N_inner (axis 2 after the split) is fully unrolled into 4 parallel
    // accumulators (NOT a runtime for-loop).
    CHECK(!contains(bufmu, "for (uint a2 ="));
    CHECK(contains(bufmu, "float _acc3_0 = 0.0f"));
    CHECK(contains(bufmu, "float _acc3_1 = 0.0f"));
    CHECK(contains(bufmu, "float _acc3_2 = 0.0f"));
    CHECK(contains(bufmu, "float _acc3_3 = 0.0f"));
    // ONE K-loop (axis 3 = shifted reduce axis), not four.
    CHECK(contains(bufmu, "for (uint a3 = 0; a3 < 8"));
    {
      const char *p = bufmu;
      int n_k_loops = 0;
      while ((p = strstr(p, "for (uint a3 = 0; a3 < 8")) != NULL) {
        n_k_loops++; p++;
      }
      CHECK_EQ(n_k_loops, 1);
    }
    // Four MAD statements inside the K-loop, each with the UPCAST RANGE
    // substituted by the literal 0/1/2/3.
    CHECK(contains(bufmu, "_acc3_0 = _acc3_0 + "));
    CHECK(contains(bufmu, "_acc3_1 = _acc3_1 + "));
    CHECK(contains(bufmu, "_acc3_2 = _acc3_2 + "));
    CHECK(contains(bufmu, "_acc3_3 = _acc3_3 + "));
    // The B address still has the N_outer*4 stride; per-lane offset is
    // the literal 0/1/2/3 (NOT a2).
    CHECK(contains(bufmu, "(int)(a1) * (int)(4)"));
    CHECK(!contains(bufmu, "+ (int)(a2)"));
    // Four parallel stores at the same per-lane offsets.
    CHECK(contains(bufmu, "= _acc3_0;"));
    CHECK(contains(bufmu, "= _acc3_3;"));
    // No serial output-axis loop.
    CHECK(!contains(bufmu, "for (uint a0 ="));
    CHECK(!contains(bufmu, "for (uint a1 ="));
  }

  TEST_BEGIN("render-uop/multi-axis-reduce-upcasts-output-axis");
  // Multi-axis REDUCE (3 reduce axes) with KOP_UPCAST applied to one
  // output axis (the "conv kid=3" shape: out [N,Cout,H,W], reduce
  // (Cin,kH,kW)).  Regression for the claim that the renderer drops
  // the MAC when an output axis carries UOP_OPT_UPCAST and the REDUCE
  // has > 1 axis.  Validates that:
  //   (a) the UPCAST inner axis renders as a #pragma unroll for-loop,
  //   (b) each iteration declares its own accumulator,
  //   (c) the reduce nest (3 axes) sits INSIDE that loop with the
  //       MAC `_accN = _accN + in0[...] * in1[...]` present,
  //   (d) the store at the end references the UPCAST axis in scope.
  {
    enum { N=4, COUT=8, H=4, W=4, CIN=8, KH=3, KW=3 };
    u32 out_d[4] = { N, COUT, H, W };
    u32 in_d [4] = { N, CIN, H+KH-1, W+KW-1 };
    u32 w_d  [4] = { COUT, CIN, KH, KW };
    Term Y     = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, out_d, 0);
    Term X     = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, in_d , 1);
    Term W_buf = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, w_d,   2);
    Term ins[2] = { X, W_buf };
    Term r_n  = uop_range(0, 0, N);
    Term r_co = uop_range(1, 0, COUT);
    Term r_h  = uop_range(2, 0, H);
    Term r_w  = uop_range(3, 0, W);
    Term r_ci = uop_range(4, 1, CIN);
    Term r_kh = uop_range(5, 1, KH);
    Term r_kw = uop_range(6, 1, KW);
    Term k_inW = uop_const(DT_INT32, W+KW-1);
    Term x_n   = uop_int_binary(UOP_IMUL, r_n,
                  uop_const(DT_INT32, CIN*(H+KH-1)*(W+KW-1)));
    Term x_ci  = uop_int_binary(UOP_IMUL, r_ci,
                  uop_const(DT_INT32, (H+KH-1)*(W+KW-1)));
    Term x_hi  = uop_int_binary(UOP_IADD, r_h, r_kh);
    Term x_ho  = uop_int_binary(UOP_IMUL, x_hi, k_inW);
    Term x_wi  = uop_int_binary(UOP_IADD, r_w, r_kw);
    Term x_a0  = uop_int_binary(UOP_IADD, x_n, x_ci);
    Term x_a1  = uop_int_binary(UOP_IADD, x_a0, x_ho);
    Term x_a   = uop_int_binary(UOP_IADD, x_a1, x_wi);
    Term xv    = uop_index_e(X, x_a);
    Term w_co  = uop_int_binary(UOP_IMUL, r_co,
                  uop_const(DT_INT32, CIN*KH*KW));
    Term w_ci  = uop_int_binary(UOP_IMUL, r_ci,
                  uop_const(DT_INT32, KH*KW));
    Term w_kh  = uop_int_binary(UOP_IMUL, r_kh,
                  uop_const(DT_INT32, KW));
    Term w_a0  = uop_int_binary(UOP_IADD, w_co, w_ci);
    Term w_a1  = uop_int_binary(UOP_IADD, w_a0, w_kh);
    Term w_a   = uop_int_binary(UOP_IADD, w_a1, r_kw);
    Term wv    = uop_index_e(W_buf, w_a);
    Term mul   = uop_binary(UOP_MUL, xv, wv);
    u32 raxes[3] = { 4, 5, 6 };
    Term rd    = kernel_reduce_multi(REDUCE_SUM, 3, raxes, mul);
    Term y_n   = uop_int_binary(UOP_IMUL, r_n,
                  uop_const(DT_INT32, COUT*H*W));
    Term y_co  = uop_int_binary(UOP_IMUL, r_co,
                  uop_const(DT_INT32, H*W));
    Term y_h   = uop_int_binary(UOP_IMUL, r_h,
                  uop_const(DT_INT32, W));
    Term y_a0  = uop_int_binary(UOP_IADD, y_n, y_co);
    Term y_a1  = uop_int_binary(UOP_IADD, y_a0, y_h);
    Term y_a   = uop_int_binary(UOP_IADD, y_a1, r_w);
    Term st_ma = uop_store(Y, y_a, rd);
    KOpt up    = { KOP_UPCAST, 1 /*cOut axis*/, 4 };
    Term st_up = uop_dag_apply_kopt(st_ma, up);
    CHECK(st_up != 0 && st_up != st_ma);
    char bufma[8192];
    fp = fmemopen(bufma, sizeof(bufma), "w");
    cg_render_uop_kernel(st_up, "k_conv_up", Y, ins, 2, fp);
    fclose(fp);
    // Path #1 (docs/NN/tinygrad_late_passes.md): the UPCAST'd output axis
    // is fully unrolled at the renderer level into F parallel
    // accumulators sharing ONE inner reduce nest -- the
    // register-blocking pattern from tinygrad expander.py:do_expand +
    // devectorizer.py:reduce_to_acc.  NO runtime `for (a2 ...)` loop
    // over the UPCAST'd axis; instead F=4 separate _acc5_0..3.
    CHECK(contains(bufma, "float _acc5_0 = 0.0f"));
    CHECK(contains(bufma, "float _acc5_1 = 0.0f"));
    CHECK(contains(bufma, "float _acc5_2 = 0.0f"));
    CHECK(contains(bufma, "float _acc5_3 = 0.0f"));
    CHECK(!contains(bufma, "for (uint a2 ="));
    // All three reduce nest loops emit ONCE (cin, kh, kw -> a5, a6, a7).
    CHECK(contains(bufma, "for (uint a5 = 0; a5 < 8"));
    CHECK(contains(bufma, "for (uint a6 = 0; a6 < 3"));
    CHECK(contains(bufma, "for (uint a7 = 0; a7 < 3"));
    // F separate MAD statements inside the shared reduce nest.
    CHECK(contains(bufma, "_acc5_0 = _acc5_0 + "));
    CHECK(contains(bufma, "_acc5_3 = _acc5_3 + "));
    CHECK(contains(bufma, "in0["));
    CHECK(contains(bufma, "in1["));
    // F separate stores at adjacent offsets after the shared reduce.
    CHECK(contains(bufma, "= _acc5_0;"));
    CHECK(contains(bufma, "= _acc5_3;"));
  }

  TEST_BEGIN("render-uop/parallel-accumulators-on-upcast-output-axis");
  // The "path #1" of docs/NN/tinygrad_late_passes.md, in isolation.  When
  // the heuristic UPCASTs an OUTPUT axis enclosing a REDUCE, the
  // renderer must emit F parallel accumulators sharing ONE inner
  // reduce loop -- the register-blocking pattern from tinygrad
  // codegen/late/expander.py:do_expand + devectorizer.py:reduce_to_acc
  // (lines 311-328).  Before this change the renderer emitted F
  // structurally-separate K-loops; the compiler couldn't fuse them.
  //
  // Shape: conv-flavoured contraction
  //   out [Cout=4 (UPCAST), B=2, hOut=10, wOut=10]
  //   in0=W [Cout, K=400]; in1=X [B*hOut*wOut, K]
  //   out[co,b,h,w] = sum_k W[co,k] * X[((b*hOut+h)*wOut+w), k]
  // Chosen to NOT match the TC matmul recogniser (4 output axes) nor
  // the CONV recogniser (no IDIV/IMOD in addresses).
  {
    enum { M=2, COUT=4, HW=10, K=400 };
    u32 dY[4] = { COUT, M, HW, HW };
    u32 dW[2] = { COUT, K };
    u32 dX[2] = { M*HW*HW, K };
    Term Y = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, dY, 0);
    Term W = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dW, 1);
    Term X = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dX, 2);
    Term ins[2] = { W, X };
    Term r_co = uop_range(0, 0, COUT);
    Term r_b  = uop_range(1, 0, M);
    Term r_h  = uop_range(2, 0, HW);
    Term r_w  = uop_range(3, 0, HW);
    Term r_k  = uop_range(4, 1, K);
    Term k_HW   = uop_const(DT_INT32, HW);
    Term k_HWHW = uop_const(DT_INT32, HW*HW);
    Term k_K    = uop_const(DT_INT32, K);
    Term x_bhw = uop_int_binary(UOP_IMUL, r_b, k_HWHW);
    Term x_hw  = uop_int_binary(UOP_IMUL, r_h, k_HW);
    Term x_a0  = uop_int_binary(UOP_IADD, x_bhw, x_hw);
    Term x_a1  = uop_int_binary(UOP_IADD, x_a0, r_w);
    Term x_a2  = uop_int_binary(UOP_IMUL, x_a1, k_K);
    Term x_a   = uop_int_binary(UOP_IADD, x_a2, r_k);
    Term xv    = uop_index_e(X, x_a);
    Term w_co  = uop_int_binary(UOP_IMUL, r_co, k_K);
    Term w_a   = uop_int_binary(UOP_IADD, w_co, r_k);
    Term wv    = uop_index_e(W, w_a);
    Term mul   = uop_binary(UOP_MUL, xv, wv);
    Term rd    = kernel_reduce(REDUCE_SUM, /*axis=*/4, mul);
    Term y_a0  = uop_int_binary(UOP_IMUL, r_co, uop_const(DT_INT32, M*HW*HW));
    Term y_a1  = uop_int_binary(UOP_IMUL, r_b,  k_HWHW);
    Term y_a2  = uop_int_binary(UOP_IADD, y_a0, y_a1);
    Term y_a3  = uop_int_binary(UOP_IMUL, r_h,  k_HW);
    Term y_a4  = uop_int_binary(UOP_IADD, y_a2, y_a3);
    Term y_a   = uop_int_binary(UOP_IADD, y_a4, r_w);
    Term st_pa = uop_store(Y, y_a, rd);
    // UPCAST cOut (axis 0, factor 4) -- the UPCAST'd inner half becomes
    // the new axis 1 (KAX_UPCAST), shifting K from axis 4 to axis 5.
    KOpt up_pa = { KOP_UPCAST, 0 /*cOut*/, 4 };
    Term st_pa2 = uop_dag_apply_kopt(st_pa, up_pa);
    CHECK(st_pa2 != 0 && st_pa2 != st_pa);
    char bufpa[8192];
    fp = fmemopen(bufpa, sizeof(bufpa), "w");
    cg_render_uop_kernel(st_pa2, "k_par_acc", Y, ins, 2, fp);
    fclose(fp);
    // F=4 parallel accumulator declarations BEFORE the reduce loop.
    CHECK(contains(bufpa, "float _acc5_0 = 0.0f"));
    CHECK(contains(bufpa, "float _acc5_1 = 0.0f"));
    CHECK(contains(bufpa, "float _acc5_2 = 0.0f"));
    CHECK(contains(bufpa, "float _acc5_3 = 0.0f"));
    // ONE K-loop, never four.
    {
      const char *p = bufpa;
      int n = 0;
      while ((p = strstr(p, "for (uint a5 = 0; a5 < 400")) != NULL) {
        n++; p++;
      }
      CHECK_EQ(n, 1);
    }
    // No runtime loop over the UPCAST'd axis (axis 1 after the split).
    CHECK(!contains(bufpa, "for (uint a1 ="));
    // F=4 separate MAD statements inside the reduce loop, each writing
    // to its own _acc5_k.
    CHECK(contains(bufpa, "_acc5_0 = _acc5_0 + "));
    CHECK(contains(bufpa, "_acc5_1 = _acc5_1 + "));
    CHECK(contains(bufpa, "_acc5_2 = _acc5_2 + "));
    CHECK(contains(bufpa, "_acc5_3 = _acc5_3 + "));
    // F=4 separate stores, addressed at the literal-substituted cOut
    // offsets (NOT a runtime axis var).
    CHECK(contains(bufpa, "] = _acc5_0;"));
    CHECK(contains(bufpa, "] = _acc5_1;"));
    CHECK(contains(bufpa, "] = _acc5_2;"));
    CHECK(contains(bufpa, "] = _acc5_3;"));
    // The MSL must actually compile through xcrun metal (if available).
    if (xcrun_metal_available()) CHECK_EQ(compile_msl_xcrun(bufpa), 0);
  }

  TEST_BEGIN("render-uop/parallel-acc-hoists-shared-loads");
  // Path #2 of docs/NN/tinygrad_late_passes.md: in the parallel-accumulator
  // emit, UOP_INDEX_E loads whose address does NOT depend on any UPCAST'd
  // axis must be hoisted to ONE local variable per shared load before the
  // F MAD lines, then reused.  Same conv-flavoured shape as
  // parallel-accumulators-on-upcast-output-axis (the test directly above):
  //   in0=W [Cout,K] is per-lane (depends on UPCAST'd cOut)
  //   in1=X [B*hOut*wOut,K] is shared across all F=4 lanes
  // so we expect ONE `float _sh<r>_0 = in1[...];` and four MADs each
  // referencing _sh<r>_0 (no per-MAD `in1[`).
  //
  // Source-level analogue of tinygrad
  // codegen/late/devectorizer.py:81-117 fold_expanded_index, which folds
  // adjacent INDEX nodes into one wider CAT'd INDEX + per-lane GEP at
  // the UOp-graph level.
  {
    enum { M=2, COUT=4, HW=10, K=400 };
    u32 dY[4] = { COUT, M, HW, HW };
    u32 dW[2] = { COUT, K };
    u32 dX[2] = { M*HW*HW, K };
    Term Y = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, dY, 0);
    Term W = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dW, 1);
    Term X = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dX, 2);
    Term ins[2] = { W, X };
    Term r_co = uop_range(0, 0, COUT);
    Term r_b  = uop_range(1, 0, M);
    Term r_h  = uop_range(2, 0, HW);
    Term r_w  = uop_range(3, 0, HW);
    Term r_k  = uop_range(4, 1, K);
    Term k_HW   = uop_const(DT_INT32, HW);
    Term k_HWHW = uop_const(DT_INT32, HW*HW);
    Term k_K    = uop_const(DT_INT32, K);
    Term x_bhw = uop_int_binary(UOP_IMUL, r_b, k_HWHW);
    Term x_hw  = uop_int_binary(UOP_IMUL, r_h, k_HW);
    Term x_a0  = uop_int_binary(UOP_IADD, x_bhw, x_hw);
    Term x_a1  = uop_int_binary(UOP_IADD, x_a0, r_w);
    Term x_a2  = uop_int_binary(UOP_IMUL, x_a1, k_K);
    Term x_a   = uop_int_binary(UOP_IADD, x_a2, r_k);
    Term xv    = uop_index_e(X, x_a);
    Term w_co  = uop_int_binary(UOP_IMUL, r_co, k_K);
    Term w_a   = uop_int_binary(UOP_IADD, w_co, r_k);
    Term wv    = uop_index_e(W, w_a);
    Term mul   = uop_binary(UOP_MUL, xv, wv);
    Term rd    = kernel_reduce(REDUCE_SUM, /*axis=*/4, mul);
    Term y_a0  = uop_int_binary(UOP_IMUL, r_co, uop_const(DT_INT32, M*HW*HW));
    Term y_a1  = uop_int_binary(UOP_IMUL, r_b,  k_HWHW);
    Term y_a2  = uop_int_binary(UOP_IADD, y_a0, y_a1);
    Term y_a3  = uop_int_binary(UOP_IMUL, r_h,  k_HW);
    Term y_a4  = uop_int_binary(UOP_IADD, y_a2, y_a3);
    Term y_a   = uop_int_binary(UOP_IADD, y_a4, r_w);
    Term st_pa = uop_store(Y, y_a, rd);
    KOpt up_pa = { KOP_UPCAST, 0 /*cOut*/, 4 };
    Term st_pa2 = uop_dag_apply_kopt(st_pa, up_pa);
    CHECK(st_pa2 != 0 && st_pa2 != st_pa);
    char bufsh[8192];
    fp = fmemopen(bufsh, sizeof(bufsh), "w");
    cg_render_uop_kernel(st_pa2, "k_par_acc_sh", Y, ins, 2, fp);
    fclose(fp);
    // Locate the K-loop body: everything between "for (uint a5" and the
    // matching "}" (the only inner loop here, so the next "}" closes it).
    const char *kloop = strstr(bufsh, "for (uint a5 = 0; a5 < 400");
    CHECK(kloop != NULL);
    const char *kloop_end = strchr(kloop, '}');
    CHECK(kloop_end != NULL);
    u32 body_len = (u32)(kloop_end - kloop);
    char kbody[4096];
    if (body_len >= sizeof(kbody)) body_len = sizeof(kbody) - 1;
    memcpy(kbody, kloop, body_len);
    kbody[body_len] = 0;
    // ONE shared-load declaration named `_sh5_0` (red_axis is 5 after the
    // KOP_UPCAST shift), keyed on in1 (the shared X buffer).
    CHECK(contains(kbody, "float _sh5_0 = in1["));
    // No `_sh5_1` -- only one distinct shared load.
    CHECK(!contains(kbody, "float _sh5_1 = "));
    // F=4 MAD lines, each referencing _sh5_0 instead of an inline in1[...].
    CHECK(contains(kbody, "_acc5_0 = _acc5_0 + (_sh5_0 * in0["));
    CHECK(contains(kbody, "_acc5_1 = _acc5_1 + (_sh5_0 * in0["));
    CHECK(contains(kbody, "_acc5_2 = _acc5_2 + (_sh5_0 * in0["));
    CHECK(contains(kbody, "_acc5_3 = _acc5_3 + (_sh5_0 * in0["));
    // Exactly ONE `in1[` occurrence inside the K-loop body (the hoist
    // declaration); the F MADs reuse the local.  Without path #2 there
    // would be F=4 separate `in1[` reads.
    {
      const char *p = kbody;
      int n = 0;
      while ((p = strstr(p, "in1[")) != NULL) { n++; p++; }
      CHECK_EQ(n, 1);
    }
    // And F=4 `in0[` reads (the per-lane W loads, NOT hoisted).
    {
      const char *p = kbody;
      int n = 0;
      while ((p = strstr(p, "in0[")) != NULL) { n++; p++; }
      CHECK_EQ(n, 4);
    }
    // The MSL must still compile through xcrun metal.
    if (xcrun_metal_available()) CHECK_EQ(compile_msl_xcrun(bufsh), 0);
  }

  TEST_BEGIN("render-uop/parallel-accumulators-multi-axis-upcast");
  // Two UPCAST'd output axes (cOut UPCAST=4 AND wOut UPCAST=2) -> F=8
  // parallel accumulators arranged as a 4x2 register-blocked tile.
  // The row-major decode in the renderer makes the innermost UPCAST
  // (wOut) the fast-varying lane so adjacent k indices share weights
  // (cOut-only) and inputs (wOut-only) get reloaded just enough times
  // (Um+Uw loads sustaining Um*Uw MADs) -- the classic 2D register
  // block.
  {
    enum { M=2, COUT=4, HW=10, K=20 };
    u32 dY[4] = { COUT, M, HW, HW };
    u32 dW[2] = { COUT, K };
    u32 dX[2] = { M*HW*HW, K };
    Term Y = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 4, dY, 0);
    Term W = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dW, 1);
    Term X = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dX, 2);
    Term ins[2] = { W, X };
    Term r_co = uop_range(0, 0, COUT);
    Term r_b  = uop_range(1, 0, M);
    Term r_h  = uop_range(2, 0, HW);
    Term r_w  = uop_range(3, 0, HW);
    Term r_k  = uop_range(4, 1, K);
    Term k_HW   = uop_const(DT_INT32, HW);
    Term k_HWHW = uop_const(DT_INT32, HW*HW);
    Term k_K    = uop_const(DT_INT32, K);
    Term x_bhw = uop_int_binary(UOP_IMUL, r_b, k_HWHW);
    Term x_hw  = uop_int_binary(UOP_IMUL, r_h, k_HW);
    Term x_a0  = uop_int_binary(UOP_IADD, x_bhw, x_hw);
    Term x_a1  = uop_int_binary(UOP_IADD, x_a0, r_w);
    Term x_a2  = uop_int_binary(UOP_IMUL, x_a1, k_K);
    Term x_a   = uop_int_binary(UOP_IADD, x_a2, r_k);
    Term xv    = uop_index_e(X, x_a);
    Term w_co  = uop_int_binary(UOP_IMUL, r_co, k_K);
    Term w_a   = uop_int_binary(UOP_IADD, w_co, r_k);
    Term wv    = uop_index_e(W, w_a);
    Term mul   = uop_binary(UOP_MUL, xv, wv);
    Term rd    = kernel_reduce(REDUCE_SUM, /*axis=*/4, mul);
    Term y_a0  = uop_int_binary(UOP_IMUL, r_co, uop_const(DT_INT32, M*HW*HW));
    Term y_a1  = uop_int_binary(UOP_IMUL, r_b,  k_HWHW);
    Term y_a2  = uop_int_binary(UOP_IADD, y_a0, y_a1);
    Term y_a3  = uop_int_binary(UOP_IMUL, r_h,  k_HW);
    Term y_a4  = uop_int_binary(UOP_IADD, y_a2, y_a3);
    Term y_a   = uop_int_binary(UOP_IADD, y_a4, r_w);
    Term st_pa = uop_store(Y, y_a, rd);
    // UPCAST cOut (axis 0, factor 4) -> axes shift: cOut_outer(0,LOOP,1),
    // cOut_inner(1,UPCAST,4), B(2), hOut(3), wOut(4), K(5,REDUCE).
    KOpt up_co = { KOP_UPCAST, 0, 4 };
    Term st1 = uop_dag_apply_kopt(st_pa, up_co);
    CHECK(st1 != 0 && st1 != st_pa);
    // UPCAST wOut (now axis 4, factor 2) -> wOut_outer(4,LOOP,5),
    // wOut_inner(5,UPCAST,2), K shifts to axis 6.
    KOpt up_w = { KOP_UPCAST, 4, 2 };
    Term st2 = uop_dag_apply_kopt(st1, up_w);
    CHECK(st2 != 0 && st2 != st1);
    char bufmu2[8192];
    fp = fmemopen(bufmu2, sizeof(bufmu2), "w");
    cg_render_uop_kernel(st2, "k_par_acc_2d", Y, ins, 2, fp);
    fclose(fp);
    // F=4*2=8 parallel accumulators on the (post-split) reduce axis 6.
    CHECK(contains(bufmu2, "float _acc6_0 = 0.0f"));
    CHECK(contains(bufmu2, "float _acc6_7 = 0.0f"));
    // ONE K-loop.
    {
      const char *p = bufmu2;
      int n = 0;
      while ((p = strstr(p, "for (uint a6 = 0; a6 < 20")) != NULL) {
        n++; p++;
      }
      CHECK_EQ(n, 1);
    }
    // Neither UPCAST'd axis becomes a runtime for-loop.
    CHECK(!contains(bufmu2, "for (uint a1 ="));
    CHECK(!contains(bufmu2, "for (uint a5 ="));
    // 8 stores.
    CHECK(contains(bufmu2, "= _acc6_0;"));
    CHECK(contains(bufmu2, "= _acc6_7;"));
    if (xcrun_metal_available()) CHECK_EQ(compile_msl_xcrun(bufmu2), 0);
  }

  TEST_BEGIN("render-uop/tc-pattern-match-emits-simdgroup");
  // Build matmul shape: STORE(C, m*N+n,
  //   OPT(REDUCE(MUL(A[m*K+k], B[k*N+n]), SUM, k), TC, 0)).
  // K extent = 32 (divisible by 8) -> simdgroup template fires.
  u32 dimsA[1] = { 16*32 };
  u32 dimsB[1] = { 32*16 };
  Term A = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsA);
  Term B = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsB);
  Term in_ab[2] = { A, B };
  // Output dims (M, N) and reduce dim K.
  Term r_m = uop_range(0, 0 /*LOOP*/, 16);
  Term r_n = uop_range(1, 0, 16);
  Term r_k = uop_range(2, 1 /*REDUCE*/, 32);
  Term k16_tc = uop_const(DT_INT32, 16);
  Term k32_tc = uop_const(DT_INT32, 32);
  // A[m*K + k]
  Term mK    = uop_int_binary(UOP_IMUL, r_m, k32_tc);
  Term addrA = uop_int_binary(UOP_IADD, mK, r_k);
  Term ldA   = uop_index_e(A, addrA);
  // B[k*N + n]
  Term kN    = uop_int_binary(UOP_IMUL, r_k, k16_tc);
  Term addrB = uop_int_binary(UOP_IADD, kN, r_n);
  Term ldB   = uop_index_e(B, addrB);
  // MUL + REDUCE(SUM, k_axis=2)
  Term mul_tc = uop_binary(UOP_MUL, ldA, ldB);
  Term redM  = kernel_reduce(REDUCE_SUM, /*axis=*/2, mul_tc);
  Term tc_v  = uop_opt(redM, UOP_OPT_TC, 0);
  // C[m*N + n]
  Term mN    = uop_int_binary(UOP_IMUL, r_m, k16_tc);
  Term addrC = uop_int_binary(UOP_IADD, mN, r_n);
  Term st_tc = uop_store(out, addrC, tc_v);
  char buftc[2048];
  fp = fmemopen(buftc, sizeof(buftc), "w");
  cg_render_uop_kernel(st_tc, "k_gemm", out, in_ab, 2, fp);
  fclose(fp);
  CHECK(contains(buftc, "/* TC simdgroup_matrix matmul"));
  CHECK(contains(buftc, "simdgroup_matrix<float, 8, 8> _a_mat"));
  CHECK(contains(buftc, "simdgroup_matrix<float, 8, 8> _b_mat"));
  CHECK(contains(buftc, "simdgroup_matrix<float, 8, 8> _c_mat"));
  CHECK(contains(buftc, "simdgroup_load(_a_mat"));
  CHECK(contains(buftc, "simdgroup_load(_b_mat"));
  CHECK(contains(buftc, "simdgroup_multiply_accumulate(_c_mat"));
  CHECK(contains(buftc, "simdgroup_store(_c_mat"));
  CHECK(contains(buftc, "for (uint a2 = 0; a2 < 32; a2 += 8)"));
  // Outer loops over M, N still emitted.
  CHECK(contains(buftc, "for (uint a0 = 0; a0 < 16"));
  CHECK(contains(buftc, "for (uint a1 = 0; a1 < 16"));

  TEST_BEGIN("render-uop/tc-non-multiple-of-8-falls-back");
  // K extent = 7 (not divisible by 8) -> F2b skips, F1e accumulator.
  Term r_k_bad = uop_range(3, 1, 7);
  Term mK_bad    = uop_int_binary(UOP_IMUL, r_m, uop_const(DT_INT32, 7));
  Term addrA_bad = uop_int_binary(UOP_IADD, mK_bad, r_k_bad);
  Term ldA_bad   = uop_index_e(A, addrA_bad);
  Term kN_bad    = uop_int_binary(UOP_IMUL, r_k_bad, k16_tc);
  Term addrB_bad = uop_int_binary(UOP_IADD, kN_bad, r_n);
  Term ldB_bad   = uop_index_e(B, addrB_bad);
  Term mul_bad   = uop_binary(UOP_MUL, ldA_bad, ldB_bad);
  Term red_bad   = kernel_reduce(REDUCE_SUM, /*axis=*/3, mul_bad);
  Term tc_bad    = uop_opt(red_bad, UOP_OPT_TC, 0);
  Term st_bad    = uop_store(out, addrC, tc_bad);
  char buftc2[2048];
  fp = fmemopen(buftc2, sizeof(buftc2), "w");
  cg_render_uop_kernel(st_bad, "k_gemm_bad", out, in_ab, 2, fp);
  fclose(fp);
  CHECK(contains(buftc2, "/* TC tile mismatch"));
  // K=7 (<= RMU_REDUCE_UNROLL_MAX) -> default reduce-loop unroll.
  CHECK(contains(buftc2, "#pragma unroll(7)"));
  CHECK(contains(buftc2, "_acc3 = _acc3 + ("));

  TEST_BEGIN("render-uop/reduce-max-uses-fmax");
  Term ld_max_in = uop_index_e(in0, r_red_ax);
  Term red_max = kernel_reduce(REDUCE_MAX, /*axis=*/1, ld_max_in);
  Term st_red_max = uop_store(out, r_out, red_max);
  char bufrm[2048];
  fp = fmemopen(bufrm, sizeof(bufrm), "w");
  cg_render_uop_kernel(st_red_max, "k_max", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(bufrm, "= -INFINITY"));
  CHECK(contains(bufrm, "fmax(_acc1, "));

  TEST_BEGIN("render-uop/nested-reduce-axis-dep-nests-loops");
  // out[i] = sum_j(in[i] * sum_k m[j,k]).  The outer REDUCE over j
  // wraps -- in an elementwise MUL -- an inner REDUCE over k whose
  // body m[j,k] references the OUTER reduce's axis var `a1` (j).  The
  // inner reduce's accumulator loop must therefore be emitted INSIDE
  // the outer reduce's loop, not hoisted above it.  A flat hoist puts
  // the `a2` loop's body `in1[a1*5 + a2]` before `a1` is declared --
  // nvrtc/MSL `identifier "a1" is undefined`.  This is the bug-1 shape
  // (blocks scaled-dot-product attention: softmax-over-scores nests a
  // per-row reduce inside the row reduce).
  {
    u32 dN_i[1] = { 4 };
    u32 dN_m[2] = { 3, 5 };
    // Distinct instances: out_n and in_n share dtype/shape, so without an
    // explicit instance id they hash-cons to the same UOP_BUFFER and the
    // renderer would alias in_n onto the output slot.
    Term out_n = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dN_i, 0);
    Term in_n  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dN_i, 1);
    Term m_n   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dN_m, 2);
    Term in_n_bufs[2] = { in_n, m_n };
    Term ri_n = uop_range(0, 0 /*LOOP*/,   4);
    Term rj_n = uop_range(1, 1 /*REDUCE*/, 3);
    Term rk_n = uop_range(2, 1 /*REDUCE*/, 5);
    Term jk_n = uop_int_binary(
        UOP_IADD,
        uop_int_binary(UOP_IMUL, rj_n, uop_const(DT_INT32, 5)), rk_n);
    Term inner_n = kernel_reduce(REDUCE_SUM, /*axis=*/2,
                              uop_index_e(m_n, jk_n));
    Term body_n  = uop_binary(UOP_MUL, uop_index_e(in_n, ri_n), inner_n);
    Term outer_n = kernel_reduce(REDUCE_SUM, /*axis=*/1, body_n);
    Term st_n    = uop_store(out_n, ri_n, outer_n);
    char bufn[2048];
    fp = fmemopen(bufn, sizeof(bufn), "w");
    cg_render_uop_kernel(st_n, "k_nested_red", out_n, in_n_bufs, 2, fp);
    fclose(fp);
    // The `a2` loop opens AFTER the `a1` loop opens (nesting), and the
    // inner reduce's `_acc2` declaration appears AFTER `for (uint a1`.
    char *p_a1 = strstr(bufn, "for (uint a1 = 0");
    char *p_a2 = strstr(bufn, "for (uint a2 = 0");
    char *p_ac2 = strstr(bufn, "float _acc2");
    CHECK(p_a1 != NULL);
    CHECK(p_a2 != NULL);
    CHECK(p_ac2 != NULL);
    CHECK(p_a1 < p_ac2);   // outer loop opens before inner accumulator
    CHECK(p_ac2 < p_a2);   // inner accumulator declared before its loop
    // The inner reduce body references the outer reduce's axis var `a1`
    // -- which is in scope only because the `a2` loop is nested inside
    // the `a1` loop.
    CHECK(contains(bufn, "_acc2 = _acc2 + in1["));
    char *p_inner_body = strstr(bufn, "_acc2 = _acc2 + in1[");
    CHECK(p_inner_body != NULL && strstr(p_inner_body, "a1") != NULL
          && strstr(p_inner_body, "a1") < strstr(p_inner_body, ";"));
    // The outer combine consumes the inner accumulator.
    CHECK(contains(bufn, "_acc1 = _acc1 + (in0[a0] * _acc2)"));
  }

  TEST_BEGIN("render-uop/value-dependent-reduces-stay-siblings");
  // out[r] = (sum_k x[r,k]) - (max_k x[r,k]).  Two reduces where the
  // second's RESULT is used by the store -- but neither reduce's body
  // references the OTHER's reduce-axis var.  They must emit as SIBLING
  // loops, both inside the output-r loop, NOT nested.  A reduce-loop
  // placement that descended through a sibling reduce's body when
  // testing axis use would wrongly nest the sum loop inside the max
  // loop (the softmax-shape regression: softmax's sum-of-exp body
  // references the max reduce's `_accN` but the max axis is bound).
  {
    u32 dS_i[1] = { 5 };
    u32 dS_x[2] = { 5, 7 };
    Term out_s = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dS_i, 0);
    Term x_s   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 2, dS_x, 1);
    Term in_s_bufs[1] = { x_s };
    Term rr   = uop_range(0, 0 /*LOOP*/,   5);
    Term rk1  = uop_range(1, 1 /*REDUCE*/, 7);
    Term rk2  = uop_range(2, 1 /*REDUCE*/, 7);
    Term k7   = uop_const(DT_INT32, 7);
    Term ad1  = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, rr, k7), rk1);
    Term ad2  = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, rr, k7), rk2);
    Term sum_k = kernel_reduce(REDUCE_SUM, /*axis=*/1, uop_index_e(x_s, ad1));
    Term max_k = kernel_reduce(REDUCE_MAX, /*axis=*/2, uop_index_e(x_s, ad2));
    Term diff  = uop_binary(UOP_ADD, sum_k, uop_binary(UOP_NEG, max_k, max_k));
    Term st_s  = uop_store(out_s, rr, diff);
    char bufs2[2048];
    fp = fmemopen(bufs2, sizeof(bufs2), "w");
    cg_render_uop_kernel(st_s, "k_sib", out_s, in_s_bufs, 1, fp);
    fclose(fp);
    // Both reduce loops are present and neither is nested inside the
    // other: the `_acc2` declaration comes after the `a1` loop's body
    // closes, not inside it.
    char *p_a1 = strstr(bufs2, "for (uint a1 = 0");
    char *p_a2 = strstr(bufs2, "for (uint a2 = 0");
    char *p_ac1 = strstr(bufs2, "float _acc1");
    char *p_ac2 = strstr(bufs2, "float _acc2");
    CHECK(p_a1 != NULL && p_a2 != NULL);
    CHECK(p_ac1 != NULL && p_ac2 != NULL);
    // _acc2 declared after the a1 loop opened -- siblings emit in
    // sequence; if a2 were nested in a1, _acc2 would sit between
    // `for a1` and the a1 combine.  The a1 combine (`_acc1 = _acc1`)
    // must precede the _acc2 declaration.
    char *p_comb1 = strstr(bufs2, "_acc1 = _acc1");
    CHECK(p_comb1 != NULL && p_comb1 < p_ac2);
  }

  TEST_BEGIN("render-uop/local-upcast-global-decode");
  // matmul-shaped reduce STORE with KOP_UPCAST(N, 4) then
  // KOP_LOCAL(N_outer, 4).  After the two DAG splits the N axis-line is
  // [N_outer (KAX_LOOP -> promoted GLOBAL), N_local (KAX_LOCAL, ext 4),
  // N_inner (KAX_UPCAST, ext 4)] and M is KAX_LOOP -> promoted GLOBAL.
  // With a LOCAL axis present the renderer decodes the GLOBAL axes from
  // `tg` (not `tid`) and the LOCAL axis from `tt`; the bounds guard
  // becomes `tg >= prod(GLOBAL extents)`.
  {
    u32 dC_lu[2] = { 32, 64 };
    u32 dA_lu[2] = { 32, 8  };
    u32 dB_lu[2] = { 8,  64 };
    Term C_lu = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dC_lu);
    Term A_lu = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dA_lu);
    Term B_lu = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dB_lu);
    Term in_lu[2] = { A_lu, B_lu };
    Term rm_lu = uop_range(0, 0 /*LOOP*/,   32);
    Term rn_lu = uop_range(1, 0 /*LOOP*/,   64);
    Term rk_lu = uop_range(2, 1 /*REDUCE*/, 8);
    Term k8_lu  = uop_const(DT_INT32, 8);
    Term k64_lu = uop_const(DT_INT32, 64);
    Term aA_lu  = uop_index_e(A_lu, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rm_lu, k8_lu), rk_lu));
    Term aB_lu  = uop_index_e(B_lu, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rk_lu, k64_lu), rn_lu));
    Term mm_lu  = uop_binary(UOP_MUL, aA_lu, aB_lu);
    Term rd_lu  = kernel_reduce(REDUCE_SUM, /*axis=*/2, mm_lu);
    Term aC_lu  = uop_int_binary(UOP_IADD,
                                 uop_int_binary(UOP_IMUL, rm_lu, k64_lu), rn_lu);
    Term st_lu  = uop_store(C_lu, aC_lu, rd_lu);
    KOpt up_lu = { KOP_UPCAST, 1 /*N axis*/, 4 };
    Term st_lu1 = uop_dag_apply_kopt(st_lu, up_lu);
    CHECK(st_lu1 != 0 && st_lu1 != st_lu);
    // After UPCAST: axes M(0), N_outer(1, ext 16), N_inner(2, UPCAST 4),
    // K(3, REDUCE).  LOCAL-split N_outer (axis 1) by 4.
    KOpt lc_lu = { KOP_LOCAL, 1 /*N_outer*/, 4 };
    Term st_lu2 = uop_dag_apply_kopt(st_lu1, lc_lu);
    CHECK(st_lu2 != 0 && st_lu2 != st_lu1);
    char buflu[4096];
    fp = fmemopen(buflu, sizeof(buflu), "w");
    cg_render_uop_kernel(st_lu2, "k", C_lu, in_lu, 2, fp);
    fclose(fp);
    // GLOBAL grid = M(32) * N_outer(64/4/4 = 4) = 128 threadgroups,
    // decoded from `tg`.
    CHECK(contains(buflu, "if (tg >= 128u) return;"));
    CHECK(contains(buflu, "% 32u; /* global"));      // M decode off tg
    CHECK(contains(buflu, "(tg /"));                  // N_outer decode off tg
    CHECK(!contains(buflu, "tid /"));                 // nothing off tid
    // LOCAL axis (axis 2 after the second split) -> `uint a2 = tt;`
    CHECK(contains(buflu, "uint a2 = tt; /* local"));
    // UPCAST axis (axis 3, the inner N split) is fully unrolled into F=4
    // parallel accumulators by the renderer's reduce_to_acc analog
    // (NOT a runtime `for (uint a3 ...)`).  Names: _acc4_0.._3 (the
    // reduce axis shifted to 4 by the two splits).
    CHECK(!contains(buflu, "for (uint a3 ="));
    CHECK(contains(buflu, "float _acc4_0 = 0.0f"));
    CHECK(contains(buflu, "float _acc4_3 = 0.0f"));
    // The MSL must actually compile through xcrun metal (if available).
    if (xcrun_metal_available()) CHECK_EQ(compile_msl_xcrun(buflu), 0);
  }

  TEST_BEGIN("render-uop/two-local-axes-tt-decode");
  // matmul-shaped reduce STORE with KOP_UPCAST(N,4), then KOP_LOCAL on
  // both N_outer (4) and M (4) -> TWO KAX_LOCAL axes in the lifted DAG.
  // The renderer must decode each LOCAL axis from `tt` with its own
  // (stride, modulus): the innermost-in-ranges[] one is `tt % le`, the
  // next is `(tt / le_inner) % le`.  Threadgroup size = prod(LOCAL) =
  // 16; GLOBAL grid = M_outer(8) * N_outer(4) = 32 threadgroups (off tg).
  {
    u32 dC_2l[2] = { 32, 64 };
    u32 dA_2l[2] = { 32, 8  };
    u32 dB_2l[2] = { 8,  64 };
    Term C_2l = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dC_2l);
    Term A_2l = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dA_2l);
    Term B_2l = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, dB_2l);
    Term in_2l[2] = { A_2l, B_2l };
    Term rm_2l = uop_range(0, 0 /*LOOP*/,   32);
    Term rn_2l = uop_range(1, 0 /*LOOP*/,   64);
    Term rk_2l = uop_range(2, 1 /*REDUCE*/, 8);
    Term k8_2l  = uop_const(DT_INT32, 8);
    Term k64_2l = uop_const(DT_INT32, 64);
    Term aA_2l  = uop_index_e(A_2l, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rm_2l, k8_2l), rk_2l));
    Term aB_2l  = uop_index_e(B_2l, uop_int_binary(UOP_IADD,
                                  uop_int_binary(UOP_IMUL, rk_2l, k64_2l), rn_2l));
    Term mm_2l  = uop_binary(UOP_MUL, aA_2l, aB_2l);
    Term rd_2l  = kernel_reduce(REDUCE_SUM, /*axis=*/2, mm_2l);
    Term aC_2l  = uop_int_binary(UOP_IADD,
                                 uop_int_binary(UOP_IMUL, rm_2l, k64_2l), rn_2l);
    Term st_2l  = uop_store(C_2l, aC_2l, rd_2l);
    // UPCAST N (axis 1) by 4: M(0), N_outer(1,LOOP,16), N_inner(2,UPCAST,4), K(3,REDUCE)
    KOpt up_2l = { KOP_UPCAST, 1, 4 };
    Term s1 = uop_dag_apply_kopt(st_2l, up_2l);
    CHECK(s1 != 0 && s1 != st_2l);
    // LOCAL N_outer (axis 1) by 4: M(0), N_oo(1,LOOP,4), N_ol(2,LOCAL,4), N_inner(3,UPCAST,4), K(4,REDUCE)
    KOpt lc1_2l = { KOP_LOCAL, 1, 4 };
    Term s2 = uop_dag_apply_kopt(s1, lc1_2l);
    CHECK(s2 != 0 && s2 != s1);
    // LOCAL M (axis 0) by 4: M_o(0,LOOP,8), M_l(1,LOCAL,4), N_oo(2,LOOP,4), N_ol(3,LOCAL,4), N_inner(4,UPCAST,4), K(5,REDUCE)
    KOpt lc2_2l = { KOP_LOCAL, 0, 4 };
    Term s3 = uop_dag_apply_kopt(s2, lc2_2l);
    CHECK(s3 != 0 && s3 != s2);
    char buf2l[4096];
    fp = fmemopen(buf2l, sizeof(buf2l), "w");
    cg_render_uop_kernel(s3, "k", C_2l, in_2l, 2, fp);
    fclose(fp);
    // GLOBAL grid = M_o(8) * N_oo(4) = 32 threadgroups, decoded from `tg`.
    CHECK(contains(buf2l, "if (tg >= 32u) return;"));
    // Two LOCAL axes off `tt`: a3 (N_ol, innermost in ranges[]) -> `tt % 4u`,
    // a1 (M_l) -> `(tt / 4u) % 4u`.
    CHECK(contains(buf2l, "uint a3 = tt % 4u; /* local"));
    CHECK(contains(buf2l, "uint a1 = (tt / 4u) % 4u; /* local"));
    // No bare `uint aN = tt;` (the single-LOCAL form) -- both are decoded.
    CHECK(!contains(buf2l, "= tt; /* local"));
    // UPCAST axis (a4) is fully unrolled into F=4 parallel accumulators
    // (NOT a runtime for-loop).
    CHECK(!contains(buf2l, "for (uint a4 ="));
    CHECK(contains(buf2l, "float _acc5_0 = 0.0f"));
    CHECK(contains(buf2l, "float _acc5_3 = 0.0f"));
    // The MSL must actually compile through xcrun metal (if available).
    if (xcrun_metal_available()) CHECK_EQ(compile_msl_xcrun(buf2l), 0);
  }

  TEST_BEGIN("render-uop/legacy-kax-global-decodes-tid");
  // A pre-stamped axis_type=5 (legacy KAX_GLOBAL) output range without
  // OPT joins the flat-grid decode like a promoted axis, so with no LOCAL
  // axis it reads `tid`, not `tg` (27516415: `tg` collapsed a matmul's
  // M and N onto one grid index).
  Term r_gl  = uop_range(2, 5 /*GLOBAL*/, 32);
  Term st_gl = uop_store(out, r_gl, one);
  char bufgl[2048];
  fp = fmemopen(bufgl, sizeof(bufgl), "w");
  cg_render_uop_kernel(st_gl, "k_global", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufgl, "if (tid >= 32u) return;"));
  CHECK(contains(bufgl, "uint a2 = tid; /* global ext=32 */"));
  CHECK(!contains(bufgl, "= tg;"));

  TEST_BEGIN("render-uop/reduce-axis-marked");
  // RANGE with axis_type=1 (REDUCE) emits /*reduce*/ comment.
  Term r_red   = uop_range(2, 1 /*REDUCE*/, 16);
  Term ld_red  = uop_index_e(in0, r_red);
  Term st_red  = uop_store(out, r_red, ld_red);
  char bufred[2048];
  fp = fmemopen(bufred, sizeof(bufred), "w");
  cg_render_uop_kernel(st_red, "k_red2", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(bufred, "/*reduce*/"));

  TEST_BEGIN("render-uop/cmplt-cmpeq-comparison");
  Term lt    = uop_binary(UOP_CMPLT, load_a, two);
  Term eq    = uop_binary(UOP_CMPEQ, load_a, two);
  Term st_lt = uop_store(out, r, lt);
  Term st_eq = uop_store(out, r, eq);
  char buf11[2048];
  fp = fmemopen(buf11, sizeof(buf11), "w");
  cg_render_uop_kernel(st_lt, "k_lt", out, in_bufs, 2, fp);
  fclose(fp);
  // f32 UOP_CONST now renders as as_type<float>(0xBITS) bitcast for
  // bit-exactness; the literal 2.0f is 0x40000000.
  CHECK(contains(buf11, " < as_type<float>(0x40000000u)"));
  fp = fmemopen(buf11, sizeof(buf11), "w");
  cg_render_uop_kernel(st_eq, "k_eq", out, in_bufs, 2, fp);
  fclose(fp);
  CHECK(contains(buf11, " == as_type<float>(0x40000000u)"));

  // F6: cg_render_uop_kernel_c emits a C99 kernel for CPU JIT use.
  // Same UOp DAG, different prologue (no kernel/[[buffer]]/thread attrs).
  TEST_BEGIN("render-uop-c/empty-root-prints-empty");
  char bufc0[8192];
  fp = fmemopen(bufc0, sizeof(bufc0), "w");
  CHECK(fp != NULL);
  cg_render_uop_kernel_c(/*root=*/0, "k0c", out, NULL, 0, fp);
  fclose(fp);
  CHECK(contains(bufc0, "/* empty kernel */"));
  CHECK(contains(bufc0, "void k0c"));
  CHECK(!contains(bufc0, "kernel void"));
  CHECK(!contains(bufc0, "metal_stdlib"));
  CHECK(!contains(bufc0, "[[ buffer"));

  TEST_BEGIN("render-uop-c/elementwise-add-cpu-signature");
  Term r_c    = uop_range(0, 0, 32);
  Term ld_aC  = uop_index_e(in0, r_c);
  Term ld_bC  = uop_index_e(in1, r_c);
  Term sumC   = uop_binary(UOP_ADD, ld_aC, ld_bC);
  Term st_c   = uop_store(out, r_c, sumC);
  char bufc1[4096];
  fp = fmemopen(bufc1, sizeof(bufc1), "w");
  cg_render_uop_kernel_c(st_c, "kadd", out, in_bufs, 2, fp);
  fclose(fp);
  // CPU-JIT contract: void k(out_v, ins_v, n, in_numels) (matches
  // the signature dlsym'd by cpu_jit_dispatch).
  CHECK(contains(bufc1, "void kadd(void *out_v, const void *const *ins_v"));
  CHECK(contains(bufc1, "unsigned n, const unsigned *in_numels"));
  // Pointer cast prologue.
  CHECK(contains(bufc1, "float *out = (float *)out_v;"));
  CHECK(contains(bufc1, "const float *in0 = (const float *)ins_v[0];"));
  // Body shares MSL emit; loops and loads compile as C99.
  CHECK(contains(bufc1, "for (uint a0 = 0; a0 < 32"));
  CHECK(contains(bufc1, "(in0[a0] + in1[a0])"));
  CHECK(contains(bufc1, "out[a0] = "));
  // Header: typedef + math.h so the body emit's `uint` and `sqrt` work.
  CHECK(contains(bufc1, "typedef unsigned int uint;"));
  CHECK(contains(bufc1, "<math.h>"));

  // F6 step 2: clang compile-validate the rendered C99. Writes the
  // emitted source to a temp file and shells out to `cc -c -Wall`.
  // Catches structural breakage that string-substring checks miss.
  TEST_BEGIN("render-uop-c/elementwise-add-clang-compiles");
  {
    char path[64];
    snprintf(path, sizeof(path), "/tmp/thvm_test_render_uop_c.c");
    FILE *cf = fopen(path, "w");
    CHECK(cf != NULL);
    fputs(bufc1, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "cc -std=c99 -Wall -Wextra -Werror -c %s "
             "-o /tmp/thvm_test_render_uop_c.o 2>&1",
             path);
    int rc = system(cmd);
    if (rc != 0) {
      fprintf(stderr, "=== rendered C99 that failed to compile ===\n%s===\n",
              bufc1);
    }
    CHECK(rc == 0);
    unlink(path);
    unlink("/tmp/thvm_test_render_uop_c.o");
  }

  // F6 step 3: end-to-end clang compile + dlopen + invoke. Renders the
  // C99 to a .dylib, dlopens it, calls the kernel function with real
  // input/output pointers, verifies the output matches expected.
  // Validates the FULL F6 path (render -> clang -> dl -> invoke).
  TEST_BEGIN("render-uop-c/elementwise-add-runs-via-dlopen");
  {
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(st_c, "k", out, in_bufs, 2, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step3.c";
    const char *dl_path  = "/tmp/thvm_f6_step3.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    CHECK(system(cmd) == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    float a[32], b[32], y[32];
    for (u32 i = 0; i < 32; i++) {
      a[i] = (float)i;
      b[i] = 100.0f - (float)i;
    }
    const void *ins[2] = { a, b };
    unsigned numels[2] = { 32, 32 };
    if (kfn != NULL) kfn(y, ins, 32, numels);
    // Each y[i] = a[i] + b[i] = i + (100 - i) = 100.
    for (u32 i = 0; i < 32; i++) CHECK(y[i] == 100.0f);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  // F6 step 5: extend coverage. Validate render_uop_c produces correct
  // output for shapes beyond the trivial elementwise add.
  // Helper: render -> compile -> dlopen -> invoke + verify in one pass.
  // Returns 0 on parity success, captured fail-info via stderr otherwise.

  TEST_BEGIN("render-uop-c/multi-input-elementwise-runs");
  {
    // y[i] = a[i] + b[i] * c[i] over 16 floats.
    u32 dimsM[1] = { 16 };
    Term outM = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsM, 0);
    Term aM   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsM, 1);
    Term bM   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsM, 2);
    Term cM   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsM, 3);
    Term ins[3] = { aM, bM, cM };
    Term rM   = uop_range(0, 0, 16);
    Term la   = uop_index_e(aM, rM);
    Term lb   = uop_index_e(bM, rM);
    Term lc   = uop_index_e(cM, rM);
    Term mul  = uop_binary(UOP_MUL, lb, lc);
    Term sum  = uop_binary(UOP_ADD, la, mul);
    Term stM  = uop_store(outM, rM, sum);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stM, "k", outM, ins, 3, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step5_a.c";
    const char *dl_path  = "/tmp/thvm_f6_step5_a.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    CHECK(system(cmd) == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    float aa[16], bb[16], cc[16], yy[16];
    for (u32 i = 0; i < 16; i++) {
      aa[i] = (float)i;
      bb[i] = 2.0f;
      cc[i] = 3.0f;
    }
    const void *insp[3] = { aa, bb, cc };
    unsigned numels[3] = { 16, 16, 16 };
    if (kfn != NULL) kfn(yy, insp, 16, numels);
    // y[i] = i + 2*3 = i + 6.
    for (u32 i = 0; i < 16; i++) {
      CHECK(yy[i] == (float)i + 6.0f);
    }
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/unary-neg-runs");
  {
    // y[i] = -a[i] over 8 floats.
    u32 dimsU[1] = { 8 };
    Term outU = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsU, 0);
    Term aU   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsU, 1);
    Term insU[1] = { aU };
    Term rU   = uop_range(0, 0, 8);
    Term lU   = uop_index_e(aU, rU);
    Term ng   = uop_unary(UOP_NEG, lU);
    Term stU  = uop_store(outU, rU, ng);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stU, "k", outU, insU, 1, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step5_b.c";
    const char *dl_path  = "/tmp/thvm_f6_step5_b.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    CHECK(system(cmd) == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    float aa[8], yy[8];
    for (u32 i = 0; i < 8; i++) aa[i] = (float)i;
    const void *insp[1] = { aa };
    unsigned numels[1] = { 8 };
    if (kfn != NULL) kfn(yy, insp, 8, numels);
    for (u32 i = 0; i < 8; i++) CHECK(yy[i] == -(float)i);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/reduce-sum-runs");
  {
    // 2D input shape [4, 8]; sum-reduce over axis 1 -> output [4].
    // y[i] = sum_{j=0..7} a[i*8 + j]
    u32 dimsR[1] = { 4 };
    u32 dimsRin[1] = { 32 };  // flat 4*8
    Term outR = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsR, 0);
    Term aR   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsRin, 1);
    Term insR[1] = { aR };
    Term r0   = uop_range(0, 0 /*LOOP*/, 4);
    Term r1   = uop_range(1, 1 /*REDUCE*/, 8);
    // Address: i*8 + j (linearised 2D access).
    Term k8   = uop_const(DT_INT32, 8);
    Term i_x_8 = uop_int_binary(UOP_IMUL, r0, k8);
    Term addr  = uop_int_binary(UOP_IADD, i_x_8, r1);
    Term lR   = uop_index_e(aR, addr);
    Term red  = kernel_reduce(REDUCE_SUM, /*axis=*/1, lR);
    Term stR  = uop_store(outR, r0, red);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stR, "k", outR, insR, 1, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step6.c";
    const char *dl_path  = "/tmp/thvm_f6_step6.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    int rc = system(cmd);
    if (rc != 0) {
      fprintf(stderr, "=== rendered C99 that failed to compile ===\n%s===\n",
              src);
    }
    CHECK(rc == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    float aa[32], yy[4];
    for (u32 i = 0; i < 32; i++) aa[i] = (float)i;  // 0..31
    const void *insp[1] = { aa };
    unsigned numels[1] = { 32 };
    if (kfn != NULL) kfn(yy, insp, 4, numels);
    // y[0] = 0+1+2+...+7   = 28
    // y[1] = 8+9+...+15    = 92
    // y[2] = 16+17+...+23  = 156
    // y[3] = 24+25+...+31  = 220
    CHECK(yy[0] == 28.0f);
    CHECK(yy[1] == 92.0f);
    CHECK(yy[2] == 156.0f);
    CHECK(yy[3] == 220.0f);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/reduce-max-runs");
  {
    // Same shape as reduce-sum but kind=REDUCE_MAX.
    u32 dimsM2[1]   = { 4 };
    u32 dimsMin2[1] = { 32 };
    Term outM2 = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsM2,   0);
    Term aM2   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsMin2, 1);
    Term insM2[1] = { aM2 };
    Term r0   = uop_range(0, 0, 4);
    Term r1   = uop_range(1, 1, 8);
    Term k8M2 = uop_const(DT_INT32, 8);
    Term ix8M2 = uop_int_binary(UOP_IMUL, r0, k8M2);
    Term addrM2 = uop_int_binary(UOP_IADD, ix8M2, r1);
    Term lM2  = uop_index_e(aM2, addrM2);
    Term redM2 = kernel_reduce(REDUCE_MAX, /*axis=*/1, lM2);
    Term stM2  = uop_store(outM2, r0, redM2);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stM2, "k", outM2, insM2, 1, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step7.c";
    const char *dl_path  = "/tmp/thvm_f6_step7.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    int rc = system(cmd);
    if (rc != 0) {
      fprintf(stderr, "=== rendered C99 that failed to compile ===\n%s===\n",
              src);
    }
    CHECK(rc == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    // Inject a known max value at one position per row to verify
    // the reducer picks it. row i: [i*8 .. i*8+7], with the max at
    // position i*8+7 = max_val.
    float aa[32], yy[4];
    for (u32 i = 0; i < 32; i++) aa[i] = -100.0f - (float)i;
    aa[ 7] = 1000.0f;   // row 0 max
    aa[15] = 2000.0f;   // row 1 max
    aa[23] = 3000.0f;   // row 2 max
    aa[31] = 4000.0f;   // row 3 max
    const void *insp[1] = { aa };
    unsigned numels[1] = { 32 };
    if (kfn != NULL) kfn(yy, insp, 4, numels);
    CHECK(yy[0] == 1000.0f);
    CHECK(yy[1] == 2000.0f);
    CHECK(yy[2] == 3000.0f);
    CHECK(yy[3] == 4000.0f);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/transcendentals-runs");
  {
    // Float-only unary ops via libm: sqrt/exp2/log2/recip.  Validates
    // <math.h> include emits the right calls and the math links into
    // the shared library.
    u32 dimsT[1] = { 4 };
    Term outT = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsT, 0);
    Term aT   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsT, 1);
    Term insT[1] = { aT };
    Term r    = uop_range(0, 0, 4);
    Term la   = uop_index_e(aT, r);
    Term sq   = uop_unary(UOP_SQRT,  la);
    Term stT  = uop_store(outT, r, sq);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stT, "k", outT, insT, 1, fp);
    fclose(fp);
    const char *src_path = "/tmp/thvm_f6_step8.c";
    const char *dl_path  = "/tmp/thvm_f6_step8.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    // -lm in case the libm symbols aren't auto-linked (Linux, BSD).
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s -lm 2>&1", cpu_cc(), dl_path, src_path);
    int rc = system(cmd);
    if (rc != 0) {
      fprintf(stderr, "=== rendered C99 that failed to compile ===\n%s===\n",
              src);
    }
    CHECK(rc == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    float aa[4] = {1.0f, 4.0f, 9.0f, 16.0f}, yy[4];
    const void *insp[1] = { aa };
    unsigned numels[1] = { 4 };
    if (kfn != NULL) kfn(yy, insp, 4, numels);
    CHECK(yy[0] == 1.0f);
    CHECK(yy[1] == 2.0f);
    CHECK(yy[2] == 3.0f);
    CHECK(yy[3] == 4.0f);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/bitcast-fp32-int32-runs");
  {
    // y[i] = bitcast(in[i], int32). Each input is a fp32 with known
    // bit pattern; output is the same bits as int32.
    u32 dimsB[1] = { 4 };
    Term outB = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_INT32, 1, dimsB, 0);
    Term aB   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsB, 1);
    Term insB[1] = { aB };
    Term r    = uop_range(0, 0, 4);
    Term la   = uop_index_e(aB, r);
    Term bc   = uop_bitcast(la, DT_INT32);
    Term stB  = uop_store(outB, r, bc);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(stB, "k", outB, insB, 1, fp);
    fclose(fp);
    // Confirm THVM_BITCAST appears in the rendered C.
    CHECK(contains(src, "THVM_BITCAST(int,"));
    const char *src_path = "/tmp/thvm_f6_step14.c";
    const char *dl_path  = "/tmp/thvm_f6_step14.dylib";
    FILE *cf = fopen(src_path, "w");
    fputs(src, cf);
    fclose(cf);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "%s -O2 -fPIC -shared -o %s %s 2>&1", cpu_cc(), dl_path, src_path);
    int rc = system(cmd);
    if (rc != 0) {
      fprintf(stderr, "=== rendered C99 that failed to compile ===\n%s===\n",
              src);
    }
    CHECK(rc == 0);
    void *h = dlopen(dl_path, RTLD_NOW | RTLD_LOCAL);
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *);
    KFn kfn = (KFn)dlsym(h, "k");
    CHECK(kfn != NULL);
    // 1.0f bits = 0x3F800000 = 1065353216
    // 2.0f bits = 0x40000000 = 1073741824
    // 4.0f bits = 0x40800000 = 1082130432
    // 0.0f bits = 0x00000000 = 0
    union { float f; int32_t i; } pun;
    int32_t expected[4];
    float aa[4] = {1.0f, 2.0f, 4.0f, 0.0f};
    for (u32 i = 0; i < 4; i++) {
      pun.f = aa[i]; expected[i] = pun.i;
    }
    int32_t yy[4];
    const void *insp[1] = { aa };
    unsigned numels[1] = { 4 };
    if (kfn != NULL) kfn(yy, insp, 4, numels);
    for (u32 i = 0; i < 4; i++) CHECK(yy[i] == expected[i]);
    dlclose(h);
    unlink(src_path);
    unlink(dl_path);
  }

  TEST_BEGIN("render-uop-c/bf16-const-folded-from-f32-renders-value");
  {
    // CAST(CONST f32 1.0, bf16) folds to a bf16 CONST whose payload is
    // the f32 bits of 1.0, so the C literal is the value 1.0, a floating
    // constant.
    u32 dimsH[1] = { 4 };
    Term outH = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_BF16, 1, dimsH, 0);
    Term rH   = uop_range(0, 0, 4);
    Term one  = uop_cast(uop_const(DT_FP32, 0x3F800000u), DT_BF16);
    char src[4096];
    fp = fmemopen(src, sizeof(src), "w");
    cg_render_uop_kernel_c(uop_store(outH, rH, one), "kh", outH, NULL, 0, fp);
    fclose(fp);
    CHECK(contains(src, "out[a0] = 1.0;"));
  }

  TEST_BEGIN("render-uop/tc-tiled-heuristic-geometry");
  // An M=128,N=64,K=16 matmul under OPT_TC takes the tiled emitter, whose
  // heuristic tile stages K in blocks of 8.
  {
    u32 cdimsO[2] = {128, 64};
    u32 cdimsA[2] = {128, 16};
    u32 cdimsB[2] = {16, 64};
    Term cOut = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, cdimsO);
    Term cA   = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, cdimsA);
    Term cB   = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 2, cdimsB);
    Term c_in[2] = { cA, cB };
    Term cm = uop_range(0, 5 /*GLOBAL*/, 128);
    Term cn = uop_range(1, 5 /*GLOBAL*/, 64);
    Term ck = uop_range(2, 1 /*REDUCE*/, 16);
    Term cc16 = uop_const(DT_INT32, 16);
    Term cc64 = uop_const(DT_INT32, 64);
    Term cAaddr = uop_int_binary(UOP_IADD,
                    uop_int_binary(UOP_IMUL, cm, cc16), ck);
    Term cBaddr = uop_int_binary(UOP_IADD,
                    uop_int_binary(UOP_IMUL, ck, cc64), cn);
    Term cmul = uop_binary(UOP_MUL, uop_index_e(cA, cAaddr),
                           uop_index_e(cB, cBaddr));
    Term cred = kernel_reduce(REDUCE_SUM, 2, cmul);
    Term cCaddr = uop_int_binary(UOP_IADD,
                    uop_int_binary(UOP_IMUL, cm, cc64), cn);
    Term hOpt = uop_opt(cred, UOP_OPT_TC, 0);
    Term hSt  = uop_store(cOut, cCaddr, hOpt);
    char hBuf[16384];
    FILE *hFp = fmemopen(hBuf, sizeof(hBuf), "w");
    cg_render_uop_kernel(hSt, "k_tc_heur", cOut, c_in, 2, hFp);
    fclose(hFp);
    CHECK(contains(hBuf, "TC tiled matmul"));
    CHECK(contains(hBuf, "KB=8 */"));
  }

  // out[i] = 0 < x[i] ? w[i] : 0 reads w[i] before the select, so clang needs no
  // jump; where w is shorter than the row, its load stays behind the condition.
  TEST_BEGIN("render-uop-c/select-reads-its-loads-first");
  for (u32 n_w = 5; n_w <= 8; n_w += 3) {
    u32  dims[1] = { 8 }, dims_w[1] = { n_w };
    Term outS    = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 0);
    Term inS[2]  = { uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims, 1),
                     uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims_w, 2) };
    Term iS      = uop_range(0, KAX_LOOP, 8);
    Term pos     = uop_binary(UOP_CMPLT, uop_const(DT_FP32, 0), uop_index_e(inS[0], iS));
    Term inside  = uop_int_binary(UOP_ILT, iS, uop_const(DT_INT32, n_w));
    Term gate    = n_w < 8 ? uop_int_binary(UOP_IAND, pos, inside) : pos;
    Term sel     = uop_iwhere(gate, uop_index_e(inS[1], iS), uop_const(DT_FP32, 0));
    char srcS[8192];
    fp = fmemopen(srcS, sizeof(srcS), "w");
    cg_render_uop_kernel_c(uop_store(outS, iS, sel), "k_select", outS, inS, 2, fp);
    fclose(fp);
    CHECK(contains(srcS, "_ld0 = in1[") == (n_w == 8));
    CHECK(contains(srcS, "? in1[") == (n_w < 8));
  }

  // out[i] = sum_j (x[i, j] + (j < 5 ? w[j] : INVALID)) + y[i] with the
  // output axis UPCAST 4: a lane-blocked reduce, which hoists the
  // lane-invariant padded load into one local.  The local takes its
  // expression's type (`__auto_type`), w's float, where an `int` cut 0.25
  // to 0 and 2.25 to 2.
  TEST_BEGIN("render-uop-c/lane-block-hoisted-select-keeps-float");
  {
    u32  dimsX[1] = { 48 };
    u32  dimsW[1] = { 6 };
    u32  dimsO[1] = { 8 };
    Term outL    = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsO, 0);
    Term xL      = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsX, 1);
    Term wL      = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsW, 2);
    Term yL      = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsO, 3);
    Term insL[3] = { xL, wL, yL };
    Term iL   = uop_range(0, KAX_LOOP, 8);
    Term jL   = uop_range(1, KAX_REDUCE, 6);
    Term xa   = uop_int_binary(UOP_IADD,
                               uop_int_binary(UOP_IMUL, iL, uop_const(DT_INT32, 6)), jL);
    Term pad  = uop_iwhere(uop_int_binary(UOP_ILT, jL, uop_const(DT_INT32, 5)),
                           uop_index_e(wL, jL), uop_invalid());
    Term body = uop_binary(UOP_ADD, uop_index_e(xL, xa), pad);
    Term val  = uop_binary(UOP_ADD, kernel_reduce(REDUCE_SUM, 1, body), uop_index_e(yL, iL));
    KOpt up   = { KOP_UPCAST, 0, 4 };
    Term stL  = uop_dag_apply_kopt(uop_store(outL, iL, val), up);
    static char srcL[65536];
    fp = fmemopen(srcL, sizeof(srcL), "w");
    cg_render_uop_kernel_c(stL, "k_lane_pad", outL, insL, 3, fp);
    fclose(fp);
    // The hoisted local's declaration: the line that reads `? in1[`.
    char const *sel = strstr(srcL, "? in1[");
    char const *bol = sel;
    while (bol != NULL && bol > srcL && bol[-1] != '\n') {
      bol--;
    }
    while (bol != NULL && *bol == ' ') {
      bol++;
    }
    CHECK(sel != NULL);
    CHECK(bol != NULL && strncmp(bol, "__auto_type _sh", 15) == 0);
    char const *tmpdir = getenv("TMPDIR");
    char src_path[512];
    snprintf(src_path, sizeof(src_path), "%s/thvm_lane_pad_XXXXXX.c",
             (tmpdir != NULL && tmpdir[0] != '\0') ? tmpdir : "/tmp");
    int fd = mkstemps(src_path, 2);
    CHECK(fd >= 0);
    void *h = NULL;
    char so_path[600];
    snprintf(so_path, sizeof(so_path), "%s.so", src_path);
    if (fd >= 0) {
      FILE *cf = fdopen(fd, "w");
      fputs(srcL, cf);
      fclose(cf);
      char cmd[1400];
      snprintf(cmd, sizeof(cmd), "%s -O1 -fPIC -shared -o '%s' '%s' 2>&1", cpu_cc(),
               so_path, src_path);
      CHECK(system(cmd) == 0);
      h = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    }
    CHECK(h != NULL);
    typedef void (*KFn)(void *, const void *const *, unsigned, const unsigned *,
                        const unsigned *);
    KFn kfn = (h != NULL) ? (KFn)dlsym(h, "k_lane_pad") : NULL;
    CHECK(kfn != NULL);
    float xx[48], ww[6] = { 0.25f, 1.5f, -0.75f, 2.25f, 0.5f, 100.0f }, yy[8], oo[8];
    for (u32 i = 0; i < 48; i++) {
      xx[i] = 0.5f * (float)(i / 6 + 1) + (float)(i % 6);
    }
    for (u32 i = 0; i < 8; i++) {
      yy[i] = 0.125f * (float)i;
      oo[i] = 0.0f;
    }
    const void *insp[3]   = { xx, ww, yy };
    unsigned    numels[3] = { 48, 6, 8 };
    if (kfn != NULL) {
      kfn(oo, insp, 8, numels, NULL);
    }
    for (u32 i = 0; i < 8; i++) {
      float want = 0.0f;
      for (u32 j = 0; j < 6; j++) {
        want = want + (xx[i * 6 + j] + ((j < 5) ? ww[j] : 0.0f));
      }
      want = want + yy[i];
      if (oo[i] != want) {
        fprintf(stderr, "  %s: out[%u] got %g want %g\n", test_name, i, (double)oo[i],
                (double)want);
      }
      CHECK(oo[i] == want);
    }
    if (h != NULL) {
      dlclose(h);
    }
    unlink(src_path);
    unlink(so_path);
  }

  // out[b, i, j] = the sum over r, s < 3 of x[b, p % 7, p / 7, q % 7, q / 7], where
  // p = 6 r + i and q = 6 s + j lie in a window (p < 14, p % 7 < 6, p % 7 even): the
  // gradient of a 2 x 2 pooling of 6 x 6.  With i and j UPCAST and r and s UNROLLed,
  // each of the 36 lanes keeps the one of its 9 terms that is true, and no mask; the
  // values are those of the loops.
  TEST_BEGIN("render-uop-c/unrolled-masks-fold");
  {
    enum { B = 4, NX = B * 196, NO = B * 36 };
    u32  dimsX[1] = { NX }, dimsO[1] = { NO };
    Term outM  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsO, 0);
    Term xM[1] = { uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, dimsX, 1) };
#define IC(v)        uop_const(DT_INT32, v)
#define IB(op, a, b) uop_int_binary(UOP_##op, a, b)
    Term at = uop_range(0, KAX_LOOP, B), to = at, mask = 0, red[2];
    for (u32 d = 0; d < 2; d++) {
      Term i = uop_range(1 + d, KAX_LOOP, 6);
      red[d] = uop_range(3 + d, KAX_REDUCE, 3);
      Term p = IB(IADD, IB(IMUL, red[d], IC(6)), i), q = IB(IMOD, p, IC(7));
      Term m = IB(IAND, IB(IAND, IB(ILT, p, IC(14)), IB(ILT, q, IC(6))), IB(ILT, IB(IMOD, q, IC(2)), IC(1)));
      mask = d == 0 ? m : IB(IAND, mask, m);
      at   = IB(IADD, IB(IMUL, at, IC(14)), IB(IADD, IB(IMUL, q, IC(2)), IB(IDIV, p, IC(7))));
      to   = IB(IADD, IB(IMUL, to, IC(6)), i);
    }
#undef IB
#undef IC
    Term val = uop_iwhere(mask, uop_index_e(xM[0], at), uop_const(DT_FP32, 0));
    Term stM = uop_store(outM, to, uop_reduce_ranges(REDUCE_SUM, 2, red, val));
    static char  srcM[2][1 << 18];
    static float xx[NX], oo[2][NO];
    unsigned     numels[1] = { NX };
    const void  *insp[1]   = { xx };
    for (u32 i = 0; i < NX; i++) xx[i] = 1.0f / (float)(i + 3);
    for (u32 k = 0; k < 2; k++) {
      // Last axis first, as a split shifts the ids above its own.
      KOpt opts[4] = { { KOP_UNROLL, 4, 3 }, { KOP_UNROLL, 3, 3 }, { KOP_UPCAST, 2, 6 }, { KOP_UPCAST, 1, 6 } };
      for (u32 i = 0; k == 1 && i < 4; i++) {
        stM = uop_dag_apply_kopt(stM, opts[i]);
        CHECK(stM != 0);
      }
      fp = fmemopen(srcM[k], sizeof(srcM[k]), "w");
      cg_render_uop_kernel_c(stM, "k_masks", outM, xM, 1, fp);
      fclose(fp);
      CKernel kfn = c_kernel_of(srcM[k], "k_masks");
      CHECK(kfn != NULL);
      if (kfn != NULL) kfn(oo[k], insp, NO, numels, NULL);
    }
    CHECK(contains(srcM[0], " ? "));
    char const *body = strstr(srcM[1], "void k_masks(");
    CHECK(body != NULL && !contains(body, " ? "));
    CHECK_EQ(body != NULL ? count_of(body, "+ in0[") : 0, 36);
    CHECK(oo[0][0] != 0.0f);
    CHECK(memcmp(oo[0], oo[1], sizeof(oo[0])) == 0);
  }

  thvm_free();
  TEST_REPORT();
}
