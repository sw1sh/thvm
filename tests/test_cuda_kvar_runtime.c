// test_cuda_kvar_runtime.c - a CUDA kernel over a symbolic extent loops to
// the variable's runtime value (kvar_runtime), as the CPU JIT does, not to its
// upper bound.  Builds only in the Linux+CUDA build; pends without a device.
#include "../src/thvm.c"
#include "test.h"

// The sum of the first `n` of 16 ones, over an axis whose extent is the
// variable `s` bound to n.
static float sum_of_ones(u32 s, u32 n) {
  kvar_set_runtime(s, n);
  Shape sh = {0};
  sh.ndim    = 1;
  sh.dims[0] = kvar_pack_extent(s);
  u32   tid  = tensor_alloc(&CPU_BACKEND, sh, DT_FP32);
  float ones[16];
  for (u32 i = 0; i < 16; i++) {
    ones[i] = 1.0f;
  }
  CPU_BACKEND.buf_write(TENS[tid].buf_id, ones, sizeof ones);
  Term  x   = term_new(0, TAG_TEN, DT_FP32, tid);
  Term  sum = uop_reduce(REDUCE_SUM, 0, uop_copy_dev(x, THVM_DEV_CUDA));
  Term  r   = term_resolve(thvm_realize(sum));
  float got = -1.0f;
  if (term_tag(r) == TAG_TEN) {
    u32 rt = (u32)term_val(r);
    TENS[rt].backend->buf_read(TENS[rt].buf_id, &got, sizeof got);
  }
  printf("  sum = %g (want %u; 16 is the upper bound)\n", got, n);
  return got;
}

int main(void) {
  thvm_init();
  TEST_BEGIN("cuda-kvar/init");
  if (thvm_cuda_init() != 0) {
    printf("  pend  no CUDA device: %s\n", thvm_cuda_last_error());
    thvm_free();
    return 0;
  }
  u32 s = kvar_alloc("s", 1, 16);

  TEST_BEGIN("cuda-kvar/sum-over-a-symbolic-axis-stops-at-the-runtime-value");
  CHECK(sum_of_ones(s, 5) == 5.0f);

  TEST_BEGIN("cuda-kvar/a-new-value-reaches-the-compiled-kernel");
  CHECK(sum_of_ones(s, 9) == 9.0f);

  thvm_free();
  TEST_REPORT();
}
