// test_jit_plan.c - jit_plan moves the temporaries of a captured call into one
// arena, as tinygrad's memory_plan_rewrite does (schedule/memory.py:24-59):
// values that never live together share bytes, what the host holds and what the
// call reads from before it stays, and a replay computes the same values.
#include "../src/thvm.c"
#include "test.h"

#define N (1u << 15)

static Term ten(float v) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = N;
  u32    tid  = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  float *data = (float *)malloc(N * sizeof(float));
  for (u32 i = 0; i < N; i++) data[i] = v;
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, N * sizeof(float));
  free(data);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static u32 buf_of(Term t) {
  return TENS[(u32)term_val(term_resolve(t))].buf_id;
}

static int all_are(Term t, float v) {
  float const *data = (float const *)CPU_BUFS[buf_of(t)].data;
  for (u32 i = 0; i < N; i++) {
    if (data[i] != v) return 0;
  }
  return 1;
}

static void fill(Term t, float v) {
  float *data = (float *)CPU_BUFS[buf_of(t)].data;
  for (u32 i = 0; i < N; i++) data[i] = v;
}

int main(void) {
  thvm_init();
  u64 bytes = N * sizeof(float);

  TEST_BEGIN("jit-plan/chain-shares-two-slots");
  // t[k] = (k + 2) x, each read by the next kernel only.
  Term x    = ten(1.0f);
  u32  slot = jit_capture_begin();
  CHECK(slot != 0);
  Term t[7], prev = x;
  for (u32 k = 0; k < 7; k++) {
    t[k] = thvm_realize(uop_binary(UOP_ADD, prev, x));
    prev = t[k];
  }
  jit_capture_end_with_result(t[6]);
  CHECK(jit_capture_op_count(slot) == 7);
  u32 in = buf_of(x);
  jit_capture_set_inputs(slot, &in, 1);
  // The host holds x, one value in the middle and the result.
  Term host[3] = {x, t[3], t[6]};
  u64  before  = cpu_buf_live_bytes();
  CHECK(jit_plan(slot, host, 3) == 5);
  CHECK(cpu_buf_live_bytes() == before - 3 * bytes);
  CHECK(CPU_BUFS[buf_of(t[0])].data == CPU_BUFS[buf_of(t[2])].data);
  CHECK(CPU_BUFS[buf_of(t[0])].data != CPU_BUFS[buf_of(t[1])].data);
  CHECK(CPU_BUFS[buf_of(t[3])].parent_buf_id == 0);
  CHECK(CPU_BUFS[buf_of(t[6])].parent_buf_id == 0);
  CHECK(all_are(t[3], 5.0f) && all_are(t[6], 8.0f));

  TEST_BEGIN("jit-plan/replay-computes-the-same");
  for (u32 r = 0; r < 3; r++) {
    Term y  = ten(10.0f + r);
    u32  id = buf_of(y);
    CHECK(jit_replay_with_inputs(slot, &id, 1) == 7);
    CHECK(all_are(t[3], 5.0f * (10.0f + r)));
    CHECK(all_are(t[6], 8.0f * (10.0f + r)));
  }

  TEST_BEGIN("jit-plan/a-second-plan-moves-nothing");
  CHECK(jit_plan(slot, host, 3) == 0);

  TEST_BEGIN("jit-plan/drop-frees-the-arena");
  u32 arena = CPU_BUFS[buf_of(t[0])].parent_buf_id;
  CHECK(arena != 0 && CPU_BUFS[arena].refcount == 5);
  jit_capture_drop(slot);
  CHECK(!CPU_BUFS[arena].jit_pinned);
  for (u32 k = 0; k < 6; k++) {
    if (k != 3) cpu_buf_decref(buf_of(t[k]));
  }
  CHECK(CPU_BUFS[arena].refcount == 0 && CPU_BUFS[arena].data == NULL);
  CHECK(cpu_buf_live_bytes() == before - 5 * bytes + 3 * bytes);

  TEST_BEGIN("jit-plan/a-buffer-from-before-the-call-stays");
  // No root names s and z, but the call finds bytes in them.
  {
    Term s  = ten(1.0f), z = ten(2.0f);
    u32  sl = jit_capture_begin();
    Term v  = s;
    for (u32 k = 0; k < 4; k++) v = thvm_realize(uop_binary(k == 1 ? UOP_MUL : UOP_ADD, v, z));
    jit_capture_end_with_result(v);
    CHECK(jit_plan(sl, &v, 1) == 3);
    CHECK(CPU_BUFS[buf_of(s)].parent_buf_id == 0 && all_are(s, 1.0f));
    CHECK(CPU_BUFS[buf_of(z)].parent_buf_id == 0 && all_are(z, 2.0f));
    CHECK(all_are(v, 10.0f));
    fill(s, 3.0f);
    CHECK(jit_replay(sl) == 4);
    CHECK(all_are(v, 14.0f));
    jit_capture_drop(sl);
  }

  TEST_REPORT();
}
