// A kernel's ops and bytes (cg_kernel_estimates, tinygrad's Estimates) are a
// closed form in its loop extents: a kernel with a symbolic (kvar) dim counts
// the extent bound for the run, the same as the kernel for that concrete
// shape, and never the packed kvar.  Address arithmetic is not counted, as
// tinygrad's ignore_indexing, so a symbolic {n,7} kernel, whose two loops
// need r0*7 + r1, counts what the concrete kernel's one loop of 7n does.
#include "../src/thvm.c"
#include "test.h"

static Term ten(u32 ndim, u32 d0, u32 d1) {
  Shape sh = {0};
  sh.ndim = ndim;
  sh.dims[0] = d0;
  sh.dims[1] = d1;
  u32 tid = tensor_alloc(&CPU_BACKEND, sh, DT_FP32);
  u32 n = TENS[tid].view.numel;
  float *v = malloc(n * sizeof *v);
  for (u32 i = 0; i < n; i++) {
    v[i] = 1.0f;
  }
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, n * sizeof *v);
  free(v);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

// The program over an outer dim d0 (a literal or a packed kvar).
static Term program(int which, u32 d0) {
  u32 ax[1] = {1};
  switch (which) {
    case 0:
      return uop_binary(UOP_ADD, ten(1, d0, 0), ten(1, d0, 0));
    case 1:
      return uop_reduce_multi(REDUCE_SUM, 1, ax, ten(2, d0, 3));
    default:
      return uop_binary(UOP_MUL, uop_unary(UOP_EXP2, ten(2, d0, 7)), ten(2, d0, 7));
  }
}

static char const *NAMES[3] = {"add {n}", "sum {n,3} axis 1", "exp2 {n,7} * {n,7}"};

// ops and bytes per unit of n: one add and three f32 streams; three
// combines, the input and the output; two ops on 7n elements, two inputs and
// the output.
static u64 const OPS[3] = {1, 3, 14}, BYTES[3] = {12, 16, 84};

// The ops and bytes the realize of t dispatched, as GlobalCounters counts them.
static void counted(Term t, u64 *ops, u64 *mem) {
  u64 o = GC_COUNTS[1], m = GC_COUNTS[2];
  thvm_realize(t);
  *ops = GC_COUNTS[1] - o;
  *mem = GC_COUNTS[2] - m;
}

int main(void) {
  setenv("NOOPT", "1", 1);
  thvm_init();
  int f = 0;
  u32 values[3] = {5, 13, 16};
  for (int which = 0; which < 3; which++) {
    TEST_BEGIN(NAMES[which]);
    u32 s = kvar_alloc(which == 0 ? "n0" : which == 1 ? "n1" : "n2", 1, 16);
    for (u32 i = 0; i < 3; i++) {
      u32 v = values[i];
      u64 oc, mc, os, ms;
      counted(program(which, v), &oc, &mc);
      kvar_set_runtime(s, v);
      counted(program(which, kvar_pack_extent(s)), &os, &ms);
      printf("  n=%-2u concrete ops %llu bytes %llu, symbolic ops %llu bytes %llu\n", v,
             (unsigned long long)oc, (unsigned long long)mc, (unsigned long long)os, (unsigned long long)ms);
      f += os != oc || ms != mc;
      f += oc != OPS[which] * v || mc != BYTES[which] * v;
    }
  }
  printf("  %s (%d failures)\n", f == 0 ? "ok" : "FAIL", f);
  return f == 0 ? 0 : 1;
}
