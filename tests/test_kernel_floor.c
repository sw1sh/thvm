// A kernel's floor (cg_kernel_floor_us, codegen/roofline.c) bounds its runs
// from below: each kernel here measures no faster than its floor less the
// timer's microsecond.  The floor's inputs are what any run must do: the
// distinct bytes it reads and writes, exact for an affine address whose
// coefficients separate (a transpose, a slice, a matmul's operands), one
// element for a broadcast and nothing for a load under an IWHERE branch (a
// pad), and each op times the bytes of its lanes (two for a half add), or,
// for a tensor core, of the kernel's narrowest element, never more.  The floor
// predicts the route a kernel takes, so it is the same before its first run.
#include "../src/thvm.c"
#include "test.h"

static Term ten(u32 dt, u32 ndim, u32 d0, u32 d1) {
  Shape sh = {0};
  sh.ndim = ndim;
  sh.dims[0] = d0;
  sh.dims[1] = d1;
  u32 tid = tensor_alloc(DEFAULT_BACKEND, sh, dt);
  u32 n = TENS[tid].view.numel;
  if (dt == DT_FP16) {
    u16 *v = malloc(n * sizeof *v);
    for (u32 i = 0; i < n; i++) {
      v[i] = 0x3C00;
    }
    TENS[tid].backend->buf_write(TENS[tid].buf_id, v, n * sizeof *v);
    free(v);
  } else {
    float *v = malloc(n * sizeof *v);
    for (u32 i = 0; i < n; i++) {
      v[i] = 1.0f;
    }
    TENS[tid].backend->buf_write(TENS[tid].buf_id, v, n * sizeof *v);
    free(v);
  }
  return term_new(0, TAG_TEN, dt, tid);
}

#define N (1u << 20)
#define M 256u

static Term matmul(Term a, Term b) {
  u32 d3[3] = {M, M, M}, r1[3] = {M, 1, M}, r2[3] = {1, M, M}, perm[2] = {1, 0}, ax[1] = {2};
  Term x = uop_expand(uop_reshape(a, 3, r1), 3, d3);
  Term y = uop_expand(uop_reshape(uop_permute(b, 2, perm), 3, r2), 3, d3);
  return uop_reshape(uop_reduce_multi(REDUCE_SUM, 1, ax, uop_binary(UOP_MUL, x, y)), 2, (u32[]){M, M});
}

static Term program(int which) {
  u32 n1[1] = {N}, half[2] = {0, N / 2}, perm[2] = {1, 0}, ax[1] = {1};
  switch (which) {
    case 0:
      return uop_binary(UOP_ADD, ten(DT_FP32, 1, N, 0), ten(DT_FP32, 1, N, 0));
    case 1:
      return uop_binary(UOP_ADD, ten(DT_FP32, 1, N, 0), uop_expand(ten(DT_FP32, 1, 1, 0), 1, n1));
    case 2:
      return uop_binary(UOP_ADD, uop_permute(ten(DT_FP32, 2, M, 4 * M), 2, perm), ten(DT_FP32, 2, 4 * M, M));
    case 3:
      return uop_binary(UOP_ADD, uop_shrink(ten(DT_FP32, 1, N, 0), 1, half), ten(DT_FP32, 1, N / 2, 0));
    case 4:
      return uop_binary(UOP_ADD, uop_pad(ten(DT_FP32, 1, N / 2, 0), 1, half), ten(DT_FP32, 1, N, 0));
    case 5:
      return matmul(ten(DT_FP32, 2, M, M), ten(DT_FP32, 2, M, M));
    case 6:
      return uop_reduce_multi(REDUCE_SUM, 1, ax, ten(DT_FP32, 2, N, 7));
    default:
      return uop_binary(UOP_ADD, ten(DT_FP16, 1, N, 0), ten(DT_FP16, 1, N, 0));
  }
}

static char const *NAMES[8] = {
  "add {n}", "{n} + broadcast {1}", "transpose {m,4m} + {4m,m}", "slice {n}[:n/2] + {n/2}",
  "pad {n/2} to {n} + {n}", "matmul {m,m} @ {m,m}", "sum {n,7} axis 1", "half add {n}",
};

// Bytes read, written, and the ops times their lane bytes, all of them and
// the floating-point ones.  The pad reads at most its source and at least the
// other operand, and its select is an op that is not floating-point
// arithmetic.
static double const LOAD[8] = {
  8.0 * N, 4.0 * N + 4, 32.0 * M * M, 4.0 * N, 4.0 * N, 8.0 * M * M, 28.0 * N, 4.0 * N,
};
static double const STORE[8] = {4.0 * N, 4.0 * N, 16.0 * M * M, 2.0 * N, 4.0 * N, 4.0 * M * M, 4.0 * N, 2.0 * N};
static double const LANES[8] = {4.0 * N, 4.0 * N, 16.0 * M * M, 2.0 * N, 8.0 * N, 8.0 * M * M * M, 28.0 * N, 2.0 * N};
static double const FP[8] = {4.0 * N, 4.0 * N, 16.0 * M * M, 2.0 * N, 4.0 * N, 8.0 * M * M * M, 28.0 * N, 2.0 * N};

int main(void) {
  thvm_init();
  int f = 0;
  for (int which = 0; which < 8; which++) {
    TEST_BEGIN(NAMES[which]);
    thvm_materialize(program(which));
    u32 kid = KERNELS_NEXT - 1;
    kernel_compute_consumer_counts();
    KernelEntry *ke = &KERNELS[kid];
    axes_reset_to_default(ke);
    double unfired = cg_kernel_floor_us(ke, NULL);
    kernel_bench_fire(kid);
    CgFloorInputs in;
    double t[CG_FLOOR_TERMS];
    CHECK(cg_kernel_floor_inputs(ke, &in));
    double floor = cg_kernel_floor_us(ke, t);
    u64 us = kernel_bench_us(kid, 10, 0);
    printf("  load %.0f store %.0f lanes %.0f fp %.0f | floor %.1f us (ops %.1f fp %.1f load %.1f store %.1f mem %.1f) "
           "| fastest %llu us, %s\n",
           in.load_bytes, in.store_bytes, in.lanes, in.fp_lanes, floor, t[0], t[1], t[2], t[3], t[4],
           (unsigned long long)us, kdispatch_tag(cg_kernel_dispatch_kind(kid)));
    if (which == 4) {
      f += in.load_bytes < LOAD[which] || in.load_bytes > LOAD[which] + 2.0 * N;
    } else {
      f += in.load_bytes != LOAD[which];
    }
    f += in.store_bytes != STORE[which] || in.lanes != LANES[which] || in.fp_lanes != FP[which];
    f += in.tc_lanes <= 0 || in.tc_lanes > in.lanes;
    f += floor > (double)us + 1.0 || floor != unfired;
  }
  printf("  %s (%d failures)\n", f == 0 ? "ok" : "FAIL", f);
  return f == 0 ? 0 : 1;
}
