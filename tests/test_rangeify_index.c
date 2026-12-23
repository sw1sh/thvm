// test_rangeify_index.c - a scheduled read of a computed buffer names one index
// per axis, tinygrad's STAGE.index(*src_rngs) (schedule/indexing.py:93), and a
// kernel reads the buffer at their row-major address.

#include "../src/thvm.c"
#include "test.h"
#include "tu_probes.h"

#define M 4
#define N 6
#define K 5

static f32 XS[M * N * K], RS[M * N];

static Term ten(u32 ndim, u32 const *dims, f32 const *data) {
  Shape s = {0};
  s.ndim = ndim;
  for (u32 i = 0; i < ndim; i++) {
    s.dims[i] = dims[i];
  }
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, (void *)data, (u64)TENS[tid].view.numel * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

// r[i, j] = sum_k x[i, j, k] * 1, a computed (M, N) buffer: a matmul's reduce
// keeps its buffer whatever reads it.
static Term sums(void) {
  u32 dims[3] = { M, N, K }, one[3] = { M, 1, K };
  f32 ones[M * K];
  for (u32 i = 0; i < M * K; i++) {
    ones[i] = 1.0f;
  }
  return uop_reduce(REDUCE_SUM, 2, uop_binary(UOP_MUL, ten(3, dims, XS), uop_expand(ten(3, one, ones), 3, dims)));
}

static Term leaf(u32 a, u32 b, f32 const *data) {
  u32 dims[2] = { a, b };
  return ten(2, dims, data);
}

static u32 node(Term t) { return bufferize_info_find(term_val(t)); }

// view(r) as root = view(r) * leaf reads it: the INDEX, or its PAD guard.
static Term scheduled_read(Term view, Term other) {
  Term root = uop_binary(UOP_MUL, view, other);
  bufferize_classify(root);
  run_rangeify_unified(root);
  Term value = uop_bufferize_value(rangeify_unified_bufferize_at(node(root)));
  return heap_read(term_val(value) + 0);
}

static Term out_rng(Term view, u32 a) { return rangeify_unified_out_rng_at(node(view), a); }

static void check_index(Term read, Term r, Term i, Term j) {
  CHECK_EQ(term_tag(read), TAG_UOP);
  CHECK_EQ(term_ext(read), UOP_INDEX);
  CHECK(heap_read(term_val(read)) == rangeify_unified_bufferize_at(node(r)));
  CHECK_EQ(uop_index_n(read), 2);
  CHECK(uop_index_at(read, 0) == i);
  CHECK(uop_index_at(read, 1) == j);
  CHECK_EQ(uop_src_count(read), 3);
  CHECK(uop_src_at(read, 2) == j);
}

static int holds_op(Term root, u8 op) {
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  int  found = 0;
  Term t;
  while (!found && (t = uop_walk_pop(&w)) != 0) {
    found  = term_ext(t) == op;
    u32 ns = term_ext(t) == UOP_KERNEL ? 0 : uop_src_count(t);
    for (u32 i = 0; i < ns; i++) {
      uop_walk_push(&w, uop_src_at(t, i));
    }
  }
  uop_walk_free(&w);
  return found;
}

// view(r) * 2 against want, by kernels that hold no INDEX and no BUFFERIZE.
static void check_values(Term view, f32 const *want, u32 n) {
  u32  k0   = KERNELS_NEXT;
  Term two  = thvm_materialize(uop_binary(UOP_ADD, view, view));
  CHECK(KERNELS_NEXT > k0);
  for (u32 k = k0; k < KERNELS_NEXT; k++) {
    Term root = KERNELS[k].cached_lift.store_root;
    CHECK(root != 0);
    CHECK(!holds_op(root, UOP_INDEX) && !holds_op(root, UOP_BUFFERIZE));
  }
  Term done = term_resolve(thvm_realize(two));
  CHECK_EQ(term_tag(done), TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  f32 got[2 * M * N] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)n * sizeof(f32));
  for (u32 i = 0; i < n; i++) {
    CHECK_EQ((i64)got[i], (i64)(2.0f * want[i]));
  }
}

static void test_elementwise(void) {
  Term r = sums();
  Term i = scheduled_read(r, leaf(M, N, RS));
  check_index(i, r, uop_index_at(i, 0), uop_index_at(i, 1));
  CHECK_EQ(uop_range_extent(uop_index_at(i, 0)), M);
  CHECK_EQ(uop_range_extent(uop_index_at(i, 1)), N);
  check_values(sums(), RS, M * N);
}

static void test_permute(void) {
  u32  perm[2] = { 1, 0 };
  Term r = sums(), v = uop_permute(r, 2, perm);
  Term i = scheduled_read(v, leaf(N, M, RS));
  check_index(i, r, out_rng(v, 1), out_rng(v, 0));
  f32 want[M * N];
  for (u32 a = 0; a < N; a++) {
    for (u32 b = 0; b < M; b++) {
      want[a * M + b] = RS[b * N + a];
    }
  }
  check_values(uop_permute(sums(), 2, perm), want, M * N);
}

static void test_shrink_and_flip(void) {
  u32  be[4] = { 1, 3, 2, 6 };
  Term r = sums(), v = uop_shrink(r, 2, be);
  Term i = scheduled_read(v, leaf(2, 4, RS));
  check_index(i, r, uop_int_binary(UOP_IADD, out_rng(v, 0), uop_const(DT_INT32, 1)),
              uop_int_binary(UOP_IADD, out_rng(v, 1), uop_const(DT_INT32, 2)));
  f32 want[M * N];
  for (u32 a = 0; a < 2; a++) {
    for (u32 b = 0; b < 4; b++) {
      want[a * 4 + b] = RS[(a + 1) * N + b + 2];
    }
  }
  check_values(uop_shrink(sums(), 2, be), want, 8);
  for (u32 a = 0; a < M * N; a++) {
    want[a] = RS[(a / N) * N + (N - 1 - a % N)];
  }
  check_values(uop_flip(sums(), 1u << 1), want, M * N);
}

// (4, 6) read as (8, 3): the indices are the row-major split of 3 a + b, and the
// flat address folds back to it.
static void test_reshape(void) {
  u32  d[2] = { 8, 3 };
  Term r = sums(), v = uop_reshape(r, 2, d);
  Term i = scheduled_read(v, leaf(8, 3, RS));
  CHECK_EQ(term_ext(i), UOP_INDEX);
  CHECK_EQ(uop_index_n(i), 2);
  Term flat = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, out_rng(v, 0), uop_const(DT_INT32, 3)), out_rng(v, 1));
  Term idx[2] = { uop_index_at(i, 0), uop_index_at(i, 1) };
  u32  dims[2] = { M, N };
  Term addr = ru_build_addr_with_dims(idx, 2, dims);
  for (u32 a = 0; a < 8; a++) {
    for (u32 b = 0; b < 3; b++) {
      Term from[2] = { out_rng(v, 0), out_rng(v, 1) };
      Term to  [2] = { uop_const(DT_INT32, a), uop_const(DT_INT32, b) };
      CHECK(uop_substitute(addr, from, to, 2) == uop_substitute(flat, from, to, 2));
    }
  }
  check_values(uop_reshape(sums(), 2, d), RS, M * N);
}

// A broadcast axis is read at 0; a padded read is guarded, never out of range.
static void test_expand_and_pad(void) {
  u32  d3[3] = { M, 1, N }, e3[3] = { M, 2, N };
  Term r = sums(), v = uop_expand(uop_reshape(r, 3, d3), 3, e3);
  f32  zeros[2 * M * N] = {0};
  Term i = scheduled_read(v, ten(3, e3, zeros));
  check_index(i, r, out_rng(v, 0), out_rng(v, 2));
  f32 want[2 * M * N] = {0};
  for (u32 a = 0; a < 2 * M * N; a++) {
    want[a] = RS[(a / (2 * N)) * N + a % N];
  }
  check_values(uop_expand(uop_reshape(sums(), 3, d3), 3, e3), want, 2 * M * N);

  u32  be[4] = { 0, 0, 1, 1 };
  Term p = uop_pad(sums(), 2, be);
  Term g = scheduled_read(p, leaf(M, N + 2, zeros));
  CHECK_EQ(term_ext(g), UOP_IWHERE);
  CHECK_EQ(term_ext(heap_read(term_val(g) + 1)), UOP_INDEX);
  CHECK(heap_read(term_val(g) + 2) == uop_invalid());
  for (u32 a = 0; a < M; a++) {
    for (u32 b = 0; b < N + 2; b++) {
      want[a * (N + 2) + b] = b >= 1 && b <= N ? RS[a * N + b - 1] : 0.0f;
    }
  }
  check_values(uop_pad(sums(), 2, be), want, M * (N + 2));
}

// A BUFFERIZE whose value reads another one keeps the indices.
static void test_index_survives_a_collection(void) {
  Term r = sums(), root = uop_binary(UOP_MUL, r, leaf(M, N, RS));
  bufferize_classify(root);
  run_rangeify_unified(root);
  Term held[1] = { rangeify_unified_bufferize_at(node(root)) };
  u64  hash    = uop_dag_content_hash(held[0]);
  u64  lo = gc_from_start(), hi = HEAP_NEXT;
  gc_collect(held, 1);
  for (u64 c = lo; c < hi; c++) {
    HEAP[c] = term_new(0, TAG_NUM, DT_INT32, 0xBAD);
  }
  CHECK_EQ(uop_dag_content_hash(held[0]), hash);
  Term read = heap_read(term_val(uop_bufferize_value(held[0])) + 0);
  CHECK_EQ(term_ext(read), UOP_INDEX);
  CHECK_EQ(uop_index_n(read), 2);
  CHECK_EQ(uop_range_extent(uop_index_at(read, 1)), N);
}

int main(void) {
  unsetenv("DEV");
  thvm_init();
  for (u32 i = 0; i < M * N * K; i++) {
    XS[i] = (f32)((i * 7) % 11) - 3.0f;
    RS[i / K] += XS[i];
  }
  TEST_BEGIN("rangeify-index/elementwise");
  test_elementwise();
  TEST_BEGIN("rangeify-index/permute");
  test_permute();
  TEST_BEGIN("rangeify-index/shrink-and-flip");
  test_shrink_and_flip();
  TEST_BEGIN("rangeify-index/reshape");
  test_reshape();
  TEST_BEGIN("rangeify-index/expand-and-pad");
  test_expand_and_pad();
  TEST_BEGIN("rangeify-index/survives-a-collection");
  test_index_survives_a_collection();
  thvm_free();
  TEST_REPORT();
}
