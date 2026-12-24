// test_rangeify_exact.c -- a value computed in its consumers' kernels.
//
// A node the walk realizes over some axes only, or shares as an EXPAND, gets no
// buffer: each consumer computes it at its own indices, the node's ranges
// replaced by them (ru_read_node, tinygrad's substitute at
// schedule/rangeify.py:101-102).  Every extent here is N, so a replacement
// that matched ranges by extent or by position would read a wrong element.
//
//   1. a layer norm of x plus the transpose of it: the mean and the deviation
//      nest, and each is read down the rows and down the columns;
//   2. a chain of 200 ops under one EXPAND read both ways;
//   3. a {1, N} row plus its flip: the size-1 axis has no range;
//   4. a kernel whose store reads a range no loop runs is fatal.
// Values compare byte for byte with a host reference.
#include "../src/thvm.c"
#include "test.h"
#include "tu_probes.h"

#include <sys/wait.h>

#define N 6
#define CHAIN 200

static f32 xs[N * N];

static Term leaf(u32 rows, u32 cols) {
  Shape s = {0};
  s.ndim = 2;
  s.dims[0] = rows;
  s.dims[1] = cols;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, xs, (u64)rows * cols * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term fill(u32 rows, u32 cols, f32 v) {
  u32 bits, ones[2] = { 1, 1 }, dims[2] = { rows, cols };
  memcpy(&bits, &v, sizeof bits);
  return uop_expand(uop_reshape(uop_const(DT_FP32, bits), 2, ones), 2, dims);
}

static Term across(Term col) {
  u32 dims[2] = { N, N };
  return uop_expand(col, 2, dims);
}

static Term row_sum(Term t) {
  u32 dims[2] = { N, 1 };
  return uop_reshape(uop_reduce(REDUCE_SUM, 1, t), 2, dims);
}

static Term transpose(Term t) {
  u32 perm[2] = { 1, 0 };
  return uop_permute(t, 2, perm);
}

static void realize_check(Term root, f32 const *want, u32 n) {
  Term done = term_resolve(thvm_realize(root));
  CHECK_EQ(term_tag(done), TAG_TEN);
  f32 got[N * N] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)n * sizeof(f32));
  for (u32 i = 0; i < n; i++) {
    if (memcmp(&got[i], &want[i], sizeof(f32)) != 0) {
      fprintf(stderr, "  out[%u] got=%.9g want=%.9g\n", i, got[i], want[i]);
      CHECK(0);
      return;
    }
  }
  CHECK(1);
}

static void test_layer_norm(void) {
  Term x    = leaf(N, N);
  Term mean = uop_binary(UOP_MUL, row_sum(x), fill(N, 1, 0.5f));
  Term dev  = uop_binary(UOP_ADD, x, uop_unary(UOP_NEG, across(mean)));
  Term var  = uop_binary(UOP_MUL, row_sum(uop_binary(UOP_MUL, dev, dev)), fill(N, 1, 0.25f));
  Term norm = uop_binary(UOP_MUL, dev, across(var));
  f32  d[N * N], want[N * N], v[N];
  for (u32 r = 0; r < N; r++) {
    f32 m = 0;
    for (u32 c = 0; c < N; c++) {
      m += xs[r * N + c];
    }
    v[r] = 0;
    for (u32 c = 0; c < N; c++) {
      d[r * N + c] = xs[r * N + c] - m * 0.5f;
      v[r] += d[r * N + c] * d[r * N + c];
    }
    v[r] *= 0.25f;
  }
  for (u32 r = 0; r < N; r++) {
    for (u32 c = 0; c < N; c++) {
      want[r * N + c] = d[r * N + c] * v[r] + d[c * N + r] * v[c];
    }
  }
  realize_check(uop_binary(UOP_ADD, norm, transpose(norm)), want, N * N);
}

static void test_chain(void) {
  u32  col[2] = { N, 1 };
  Term t      = uop_reshape(leaf(1, N), 2, col);
  for (u32 i = 0; i < CHAIN; i++) {
    t = uop_binary(UOP_ADD, t, fill(N, 1, (f32)(1 + i % 7)));
  }
  Term wide = across(t);
  f32  sum  = 0, want[N * N];
  for (u32 i = 0; i < CHAIN; i++) {
    sum += (f32)(1 + i % 7);
  }
  for (u32 r = 0; r < N; r++) {
    for (u32 c = 0; c < N; c++) {
      want[r * N + c] = (xs[r] + sum) + (xs[c] + sum) * 2.0f;
    }
  }
  Term both = uop_binary(UOP_ADD, wide, uop_binary(UOP_MUL, transpose(wide), fill(N, N, 2.0f)));
  realize_check(both, want, N * N);
}

static void test_unit_axis(void) {
  Term y = uop_binary(UOP_MUL, leaf(1, N), fill(1, N, 3.0f));
  f32  want[N];
  for (u32 c = 0; c < N; c++) {
    want[c] = xs[c] * 3.0f + xs[N - 1 - c] * 3.0f;
  }
  realize_check(uop_binary(UOP_ADD, y, uop_flip(y, 2)), want, N);
}

static void test_loose_range_is_fatal(void) {
  u32  n    = N;
  Term out  = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &n, 0);
  Term in   = uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &n, 1);
  Term i    = uop_range(0, KAX_LOOP, N), j = uop_range(1, KAX_REDUCE, N);
  Term read = uop_index_e(in, j);
  Term sum  = uop_reduce_ranges(REDUCE_SUM, 1, &j, read);
  CHECK(ru_check_store_ranges(uop_store(out, i, sum), NULL) != 0);
  fflush(NULL);
  pid_t pid = fork();
  if (pid == 0) {
    (void)freopen("/dev/null", "w", stderr);
    (void)ru_check_store_ranges(uop_store(out, i, read), NULL);
    _exit(0);
  }
  int status = 0;
  CHECK_EQ(waitpid(pid, &status, 0), pid);
  CHECK(!(WIFEXITED(status) && WEXITSTATUS(status) == 0));
}

int main(void) {
  thvm_init();
  for (u32 i = 0; i < N * N; i++) {
    xs[i] = (f32)((i * 7) % 11) - 4.0f;
  }
  TEST_BEGIN("rangeify-exact/layer-norm-read-both-ways");
  test_layer_norm();
  TEST_BEGIN("rangeify-exact/chain-of-200-under-a-shared-expand");
  test_chain();
  TEST_BEGIN("rangeify-exact/unit-axis");
  test_unit_axis();
  TEST_BEGIN("rangeify-exact/a-range-without-a-loop-is-fatal");
  test_loose_range_is_fatal();
  TEST_REPORT();
}
