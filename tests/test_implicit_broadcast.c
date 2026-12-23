// test_implicit_broadcast.c -- an elementwise node whose sources differ in shape.
//
// The node has the shape its sources broadcast to, as in tinygrad (_broadcast_shape,
// uop/ops.py:80-88), and materialize makes each broadcast an explicit EXPAND
// (materialize_early_rewrites):
//
//   1. an axis of extent 1, or a missing leading one, reads its one element at
//      every index: for a tensor, a computed value, a reduction and the value a
//      lambda binds;
//   2. three sources broadcast together;
//   3. extents that are neither equal nor 1 are refused;
//   4. a LOAD is its source.
#include "../src/thvm.c"
#include "test.h"
#include <setjmp.h>

#define R 3
#define C 4

static f32 grid[R * C], row[C], col[R], one[1] = { 5 };

static Term leaf(u32 ndim, u32 d0, u32 d1, f32 const *data) {
  Shape s = {0};
  s.ndim    = ndim;
  s.dims[0] = d0;
  s.dims[1] = ndim > 1 ? d1 : 0;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, shape_numel(s) * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term add(Term a, Term b) {
  return uop_binary(UOP_ADD, a, b);
}

// `root` realizes to f(r, c) at each of its R rows, or of its one row.
static void check_grid(Term root, u32 rows, f32 (*f)(u32 r, u32 c)) {
  Term done = term_resolve(thvm_realize(root));
  CHECK_EQ(term_tag(done), TAG_TEN);
  if (term_tag(done) != TAG_TEN) {
    return;
  }
  CHECK_EQ(TENS[term_val(done)].view.numel, rows * C);
  f32 got[R * C] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)rows * C * sizeof(f32));
  for (u32 r = 0; r < rows; r++) {
    for (u32 c = 0; c < C; c++) {
      CHECK(got[r * C + c] == f(r, c));
    }
  }
}

static f32 grid_row (u32 r, u32 c) { return grid[r * C + c] + row[c]; }
static f32 grid_col (u32 r, u32 c) { return grid[r * C + c] + col[r]; }
static f32 col_row  (u32 r, u32 c) { return col[r] + row[c]; }
static f32 grid_rows(u32 r, u32 c) { return grid[r * C + c] + 2 * row[c]; }
static f32 grid_sum (u32 r, u32 c) { return grid[r * C + c] + grid[r * C] + grid[r * C + 1] + grid[r * C + 2] + grid[r * C + 3]; }
static f32 row_one  (u32 r, u32 c) { (void)r; return row[c] + one[0]; }
static f32 row_ones (u32 r, u32 c) { (void)r; return row[c] + 2 * one[0]; }
static f32 row_twice(u32 r, u32 c) { (void)r; return 2 * row[c]; }
static f32 row_plain(u32 r, u32 c) { (void)r; return row[c]; }
static f32 where    (u32 r, u32 c) { return grid[r * C + c] < col[r] ? row[c] : one[0]; }

static void test_leaves(void) {
  check_grid(add(leaf(2, R, C, grid), leaf(2, 1, C, row)), R, grid_row);
  check_grid(add(leaf(2, 1, C, row), leaf(2, R, C, grid)), R, grid_row);
  check_grid(add(leaf(2, R, C, grid), leaf(2, R, 1, col)), R, grid_col);
  check_grid(add(leaf(2, R, C, grid), leaf(1, C, 0, row)), R, grid_row);
  check_grid(add(leaf(2, R, 1, col), leaf(1, C, 0, row)), R, col_row);
  check_grid(add(leaf(1, 1, 0, one), leaf(1, C, 0, row)), 1, row_one);
}

static void test_computed(void) {
  Term o = leaf(1, 1, 0, one), r = leaf(2, 1, C, row), g = leaf(2, R, C, grid);
  check_grid(add(add(o, o), leaf(1, C, 0, row)), 1, row_ones);
  check_grid(add(g, add(r, r)), R, grid_rows);
  // A reduction drops its axis.
  u32 kept[2] = { R, 1 };
  check_grid(add(g, uop_reshape(uop_reduce(REDUCE_SUM, 1, g), 2, kept)), R, grid_sum);
}

static void test_lambda_bound(void) {
  u64  lam = heap_alloc(1), app = heap_alloc(2);
  Term var = term_new(0, TAG_VAR, 0, lam);
  heap_set(lam, add(leaf(2, R, C, grid), var));
  heap_set(app + 0, term_new(0, TAG_LAM, 0, lam));
  heap_set(app + 1, leaf(2, 1, C, row));
  check_grid(term_new(0, TAG_APP, 0, app), R, grid_row);
}

static void test_three_sources(void) {
  Term less = uop_binary(UOP_CMPLT, leaf(2, R, C, grid), leaf(2, R, 1, col));
  check_grid(uop_where(less, leaf(1, C, 0, row), leaf(1, 1, 0, one)), R, where);
}

static void check_refused(Term sum) {
  jmp_buf jb;
  int     refused = 0;
  thvm_heap_exhaust_jmp = &jb;
  if (setjmp(jb) != 0) {
    refused = 1;
  } else {
    thvm_materialize(sum);
  }
  thvm_heap_exhaust_jmp = NULL;
  CHECK(refused);
}

static void test_refused(void) {
  check_refused(add(leaf(2, R, C, grid), leaf(1, R, 0, col)));
  // Equal element counts are not enough.
  check_refused(add(leaf(2, 2, 2, grid), leaf(1, 4, 0, row)));
}

static void test_load(void) {
  check_grid(uop_load(leaf(1, C, 0, row)), 1, row_plain);
  check_grid(add(uop_load(leaf(1, C, 0, row)), uop_load(uop_load(leaf(1, C, 0, row)))), 1, row_twice);
}

int main(void) {
  setenv("DEV", "cpu", 1);
  thvm_init();
  for (u32 i = 0; i < R * C; i++) {
    grid[i] = (f32)(i + 1);
  }
  for (u32 i = 0; i < C; i++) {
    row[i] = (f32)(100 * (i + 1));
  }
  for (u32 i = 0; i < R; i++) {
    col[i] = (f32)(4 * i + 3);
  }
  TEST_BEGIN("implicit-broadcast/leaves");
  test_leaves();
  TEST_BEGIN("implicit-broadcast/computed");
  test_computed();
  TEST_BEGIN("implicit-broadcast/lambda-bound");
  test_lambda_bound();
  TEST_BEGIN("implicit-broadcast/three-sources");
  test_three_sources();
  TEST_BEGIN("implicit-broadcast/refused");
  test_refused();
  TEST_BEGIN("implicit-broadcast/load");
  test_load();
  thvm_free();
  TEST_REPORT();
}
