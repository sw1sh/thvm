// test_mem_plan_boundary.c -- a kernel's output lives until the last kernel that
// reads it, tinygrad's memory_plan_rewrite (schedule/memory.py:24-53).
//
// Each case plans one graph without running it, checks which outputs share
// memory, then realizes a second copy of the graph and compares its values with
// a host reference.  Small integers keep every sum exact.
#include "../src/thvm.c"
#include "test.h"

#define N     64
#define D     6
#define STEPS 5

static f32 X[N * D];

static Term mat(void) {
  Shape s = {0};
  s.ndim    = 2;
  s.dims[0] = N;
  s.dims[1] = D;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, X, sizeof X);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term add(Term a, Term b) { return uop_binary(UOP_ADD, a, b); }
static Term neg(Term a)         { return uop_unary(UOP_NEG, a); }
static Term rows(Term a)        { return uop_reduce(REDUCE_SUM, 1, a); }

// One value per row, repeated along the row.
static Term wide(Term t) {
  u32 r[2] = { N, 1 };
  u32 e[2] = { N, D };
  return uop_expand(uop_reshape(t, 2, r), 2, e);
}

// One value per column, repeated down the column.
static Term tall(Term t) {
  u32 r[2] = { 1, D };
  u32 e[2] = { N, D };
  return uop_expand(uop_reshape(t, 2, r), 2, e);
}

static u8 *out_data(KernelEntry const *ke) {
  return (u8 *)CPU_BUFS[TENS[ke->output_tid].buf_id].data;
}

static u64 out_bytes(KernelEntry const *ke) {
  return dtype_storage_bytes(ke->output_dtype, (u64)ke->output_numel);
}

static int overlap(KernelEntry const *a, KernelEntry const *b) {
  return out_data(a) < out_data(b) + out_bytes(b)
      && out_data(b) < out_data(a) + out_bytes(a);
}

// Plans `root`: the kernels scheduled, the distinct places their outputs start,
// and the reads of an output that a kernel launched since has written over.
typedef struct {
  u32 kernels;
  u32 places;
  u32 lost;
} Plan;

static Plan plan(Term root) {
  Plan p  = { 0, 0, 0 };
  u32  k0 = KERNELS_NEXT;
  thvm_materialize(root);
  p.kernels = KERNELS_NEXT - k0;
  for (u32 k = k0; k < KERNELS_NEXT; k++) {
    KernelEntry const *ke = &KERNELS[k];
    u32 seen = 0;
    for (u32 j = k0; j < k; j++) {
      seen |= out_data(&KERNELS[j]) == out_data(ke);
    }
    p.places += !seen;
    for (u32 i = 0; i < ke->n_inputs; i++) {
      u32 from = TENS[ke->input_tids[i]].producer_kid;
      if (from < k0) {
        continue;
      }
      for (u32 j = from + 1; j <= k; j++) {
        p.lost += overlap(&KERNELS[from], &KERNELS[j]);
      }
    }
  }
  return p;
}

static void check_values(Term root, f32 const *want) {
  static f32 got[N * D];
  Term done = term_resolve(thvm_realize(root));
  CHECK_EQ(term_tag(done), TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, sizeof got);
  for (u32 i = 0; i < N * D; i++) {
    if (got[i] != want[i]) {
      fprintf(stderr, "  out[%u] got %g want %g\n", i, got[i], want[i]);
      CHECK(got[i] == want[i]);
      return;
    }
  }
}

// STEPS times: the row sums of t, negated when `sign` is -1, broadcast onto X.
static Term chain(f32 sign) {
  Term t = mat();
  for (u32 s = 0; s < STEPS; s++) {
    Term r = rows(t);
    t = add(wide(sign < 0.0f ? neg(r) : r), mat());
  }
  return t;
}

static void chain_host(f32 sign, f32 *out) {
  memcpy(out, X, sizeof X);
  for (u32 s = 0; s < STEPS; s++) {
    for (u32 i = 0; i < N; i++) {
      f32 sum = 0.0f;
      for (u32 j = 0; j < D; j++) {
        sum += out[i * D + j];
      }
      for (u32 j = 0; j < D; j++) {
        out[i * D + j] = sign * sum + X[i * D + j];
      }
    }
  }
}

// The first row sum, broadcast, is read by the first step and again by the last
// one, always through one EXPAND.
static Term read_again(void) {
  Term first = wide(neg(rows(mat())));
  Term t     = add(first, mat());
  for (u32 s = 0; s < STEPS; s++) {
    t = add(wide(neg(rows(t))), mat());
  }
  return add(t, first);
}

static void read_again_host(f32 *out) {
  static f32 first[N];
  for (u32 i = 0; i < N; i++) {
    first[i] = 0.0f;
    for (u32 j = 0; j < D; j++) {
      first[i] -= X[i * D + j];
    }
    f32 r = first[i];
    for (u32 s = 0; s < STEPS; s++) {
      f32 sum = 0.0f;
      for (u32 j = 0; j < D; j++) {
        sum += r + X[i * D + j];
      }
      r = -sum;
    }
    for (u32 j = 0; j < D; j++) {
      out[i * D + j] = r + X[i * D + j] + first[i];
    }
  }
}

int main(void) {
  thvm_init();
  for (u32 i = 0; i < N * D; i++) {
    X[i] = (f32)(i % 5) - 2.0f;
  }
  static f32 want[N * D];

  // Three buffers in turn hold every inner sum: the one a step writes, the one
  // it reads, and the one the step before it read, free from the next step on
  // (arena_sort_events).  The root has its own.
  TEST_BEGIN("mem-plan/a-chain-of-sums-takes-three-buffers");
  {
    Plan p = plan(chain(1.0f));
    CHECK_EQ(p.kernels, STEPS + 1);
    CHECK_EQ(p.places, 4);
    CHECK_EQ(p.lost, 0);
    chain_host(1.0f, want);
    check_values(chain(1.0f), want);
  }

  // The kernel stores the negation, not the reduce under it.
  TEST_BEGIN("mem-plan/a-chain-of-negated-sums-takes-three-buffers");
  {
    Plan p = plan(chain(-1.0f));
    CHECK_EQ(p.kernels, STEPS + 1);
    CHECK_EQ(p.places, 4);
    CHECK_EQ(p.lost, 0);
    chain_host(-1.0f, want);
    check_values(chain(-1.0f), want);
  }

  // A value the first and the last kernel read keeps its buffer in between.
  TEST_BEGIN("mem-plan/a-value-read-again-is-kept");
  {
    Plan p = plan(read_again());
    CHECK_EQ(p.kernels, STEPS + 2);
    CHECK_EQ(p.places, 5);
    CHECK_EQ(p.lost, 0);
    read_again_host(want);
    check_values(read_again(), want);
  }

  // Inside a JIT capture each kernel has a buffer of its own: N row sums, then D
  // column sums three times.  A smaller output must not take the block of the row
  // sums, whose kernel has yet to launch and would allocate a second one.
  TEST_BEGIN("mem-plan/a-captured-step-allocates-each-output-once");
  {
    Term t = add(wide(rows(mat())), mat());
    for (u32 s = 0; s < 3; s++) {
      t = add(tall(uop_reduce(REDUCE_SUM, 0, t)), mat());
    }
    for (u32 i = 0; i < N * D; i++) {
      want[i] = X[i];
    }
    for (u32 s = 0; s < 4; s++) {
      static f32 next[N * D];
      for (u32 i = 0; i < N * D; i++) {
        f32 sum = 0.0f;
        for (u32 k = 0; k < (s == 0 ? D : N); k++) {
          sum += s == 0 ? want[i / D * D + k] : want[k * D + i % D];
        }
        next[i] = sum + X[i];
      }
      memcpy(want, next, sizeof next);
    }
    CPU_FREELIST_LEN = 0;
    cpu_buf_peak_reset();
    u64 before = cpu_buf_live_bytes();
    u32 k0     = KERNELS_NEXT;
    materialized_loc_jit_span_begin();
    check_values(t, want);
    materialized_loc_jit_span_end();
    CHECK_EQ(KERNELS_NEXT - k0, 5);
    CHECK_EQ(cpu_buf_peak_bytes() - before, (N + 3 * D + N * D) * sizeof(f32));
  }

  TEST_REPORT();
  return 0;
}
