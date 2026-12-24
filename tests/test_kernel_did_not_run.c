// A kernel whose dispatch fails wrote no output: the realize or the JIT replay that
// ran it returns 0 and names the kernel, instead of handing on stale bytes.

#include "../src/thvm.c"
#include "test.h"

static Term leaf(f32 const *v, u32 n) {
  Shape sh = { .ndim = 1, .dims = { n } };
  u32   t  = tensor_alloc(CURRENT_BACKEND, sh, DT_FP32);
  TENS[t].backend->buf_write(TENS[t].buf_id, v, n * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, t);
}

static f32 at0(Term t) {
  f32            v[4] = {0};
  TenDesc const *d    = &TENS[term_val(t)];
  d->backend->buf_read(d->buf_id, v, sizeof(v));
  return v[0];
}

int main(void) {
  thvm_init();
  f32 av[4] = {1, 2, 3, 4}, bv[4] = {10, 20, 30, 40};

  TEST_BEGIN("kernel-did-not-run/realize-fails-and-names-it");
  {
    Term e   = uop_binary(UOP_ADD, leaf(av, 4), leaf(bv, 4));
    Term k   = thvm_materialize(e);
    u32  kid = KERNELS_NEXT - 1;
    KERNELS[kid].cached_lift.store_root = 0;   // no route renders it
    CHECK_EQ(thvm_realize(k), 0);
    char want[32];
    snprintf(want, sizeof(want), "kernel kid=%u did not run", kid);
    CHECK(strstr(thvm_realize_error(), want) != NULL);
  }

  TEST_BEGIN("kernel-did-not-run/the-next-realize-is-clean");
  {
    Term r = thvm_realize(uop_binary(UOP_MUL, leaf(av, 4), leaf(bv, 4)));
    CHECK(r != 0 && at0(r) == 10);
    CHECK_EQ(thvm_realize_error()[0], 0);
  }

  TEST_BEGIN("kernel-did-not-run/replay-fails-and-names-it");
  {
    Term a = leaf(av, 4), b = leaf(bv, 4);
    u32  slot = jit_capture_begin();
    Term r    = thvm_realize(uop_binary(UOP_ADD, a, uop_unary(UOP_NEG, b)));
    u32  kid  = KERNELS_NEXT - 1;
    jit_capture_end_with_result(r);
    CHECK_EQ(jit_replay(slot), 1);
    CHECK_EQ(thvm_realize_error()[0], 0);
    Term root = KERNELS[kid].cached_lift.store_root;
    KERNELS[kid].cached_lift.store_root = 0;
    CHECK_EQ(jit_replay(slot), 0);
    CHECK(strstr(thvm_realize_error(), "did not run") != NULL);
    KERNELS[kid].cached_lift.store_root = root;
    CHECK_EQ(jit_replay(slot), 1);
    CHECK_EQ(thvm_realize_error()[0], 0);
    CHECK_EQ(at0(r), -9);
    jit_capture_drop(slot);
  }

  thvm_free();
  TEST_REPORT();
}
