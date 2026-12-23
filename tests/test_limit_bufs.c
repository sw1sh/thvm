// test_limit_bufs.c - the kernel-buffer cap (tinygrad _limit_bufs,
// schedule/rangeify.py:176-198) on the CPU backend.
//
// A left-deep sum of N distinct leaf tensors is one elementwise kernel with
// N inputs.  tinygrad splits a kernel whose distinct buffers exceed
// MAX_BUFS - 1 (the output takes the last slot), with
// MAX_BUFS = MAX_KERNEL_BUFFERS.value or DEVICE_MAX_BUFS.get(device, 0);
// DEVICE_MAX_BUFS has no CPU entry (rangeify.py:170), so CPU is uncapped
// unless THVM_MAX_KERNEL_BUFFERS (tinygrad's MAX_KERNEL_BUFFERS) says
// otherwise.  ru_device_max_bufs reads the variable on every schedule.

#include "../src/thvm.c"
#include "test.h"

#define LB_N     100
#define LB_ELEMS 16

// Leaf i holds (i + 1) + 64 * j at element j: every leaf differs, and every
// partial sum is an integer far below 2^24, so the f32 result is exact in
// any summation order.
static Term lb_leaf(u32 i) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = LB_ELEMS;
  u32 tid = tensor_alloc(CURRENT_BACKEND, s, DT_FP32);
  f32 data[LB_ELEMS];
  for (u32 j = 0; j < LB_ELEMS; j++) {
    data[j] = (f32)(i + 1) + 64.0f * (f32)j;
  }
  CURRENT_BACKEND->buf_write(TENS[tid].buf_id, data, sizeof(data));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

// Materialize and run `root`.  Returns the number of kernels it scheduled, the
// largest input count among them, and whether the output equals `want`.
typedef struct {
  u32 kernels;
  u32 max_inputs;
  int exact;
} LbRun;

static LbRun lb_run(Term root, f32 const *want) {
  LbRun r      = {0, 0, 0};
  u32   before = KERNELS_NEXT;
  Term  out    = wnf(thvm_materialize(root));
  r.kernels = KERNELS_NEXT - before;
  for (u32 k = before; k < KERNELS_NEXT; k++) {
    if (KERNELS[k].n_inputs > r.max_inputs) {
      r.max_inputs = KERNELS[k].n_inputs;
    }
  }
  if (term_tag(out) != TAG_TEN) {
    return r;
  }
  f32 got[LB_ELEMS];
  CURRENT_BACKEND->buf_read(TENS[(u32)term_val(out)].buf_id, got, sizeof(got));
  r.exact = 1;
  for (u32 j = 0; j < LB_ELEMS; j++) {
    if (got[j] != want[j]) {
      r.exact = 0;
    }
  }
  return r;
}

// The sum of LB_N fresh leaves.
static LbRun lb_run_sum(void) {
  Term acc = lb_leaf(0);
  for (u32 i = 1; i < LB_N; i++) {
    acc = uop_binary(UOP_ADD, acc, lb_leaf(i));
  }
  f32 want[LB_ELEMS];
  for (u32 j = 0; j < LB_ELEMS; j++) {
    want[j] = (f32)(LB_N * (LB_N + 1) / 2) + 64.0f * (f32)LB_N * (f32)j;
  }
  return lb_run(acc, want);
}

int main(void) {
  unsetenv("THVM_MAX_KERNEL_BUFFERS");
  thvm_init();

  TEST_BEGIN("limit-bufs/cpu-default-uncapped-one-kernel");
  LbRun a = lb_run_sum();
  CHECK_EQ(a.kernels, 1);
  CHECK_EQ(a.max_inputs, LB_N);
  CHECK(a.exact);

  TEST_BEGIN("limit-bufs/env-cap-8-splits-under-7-inputs");
  setenv("THVM_MAX_KERNEL_BUFFERS", "8", 1);
  LbRun b = lb_run_sum();
  // tinygrad splits sources first, so the first kernel sums 7 leaves and each
  // later one adds 6 to the sum before it.
  CHECK_EQ(b.kernels, 17);
  CHECK_EQ(b.max_inputs, 7);
  CHECK(b.exact);

  // Each p = a + b is read at j and at LB_ELEMS - 1 - j, so it realizes, and is then
  // computed by its readers (it reads two buffers).  The cap counts what is left:
  // eight leaves, not four sums.
  TEST_BEGIN("limit-bufs/a-value-computed-in-its-readers-counts-its-buffers");
  Term acc            = 0;
  f32  want[LB_ELEMS] = {0};
  for (u32 i = 0; i < 4; i++) {
    Term p = uop_binary(UOP_ADD, lb_leaf(2 * i), lb_leaf(2 * i + 1));
    Term q = uop_binary(UOP_ADD, p, uop_flip(p, 1));
    acc = acc == 0 ? q : uop_binary(UOP_ADD, acc, q);
    for (u32 j = 0; j < LB_ELEMS; j++) {
      want[j] += 2.0f * (f32)(4 * i + 3) + 128.0f * (f32)(LB_ELEMS - 1);
    }
  }
  LbRun d = lb_run(acc, want);
  CHECK(d.max_inputs <= 7);
  CHECK(d.exact);

  TEST_BEGIN("limit-bufs/env-cap-0-is-off");
  setenv("THVM_MAX_KERNEL_BUFFERS", "0", 1);
  LbRun c = lb_run_sum();
  CHECK_EQ(c.kernels, 1);
  CHECK_EQ(c.max_inputs, LB_N);
  CHECK(c.exact);

  unsetenv("THVM_MAX_KERNEL_BUFFERS");
  thvm_free();
  TEST_REPORT();
}
