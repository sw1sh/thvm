// test_kernel_inputs_ast.c -- a kernel's inputs are the tensors its AST reads.
//
// As tinygrad's split_store numbers each buffer at its first read
// (schedule/rangeify.py:283-290, 335-341), whatever graph the kernel was lowered from:
//
//   1. slots are numbered in the order the AST reads the tensors, one slot per
//      tensor however many movement chains read it;
//   2. a read the simplifier folds away leaves no slot, and the slots after it
//      move down;
//   3. a kernel's output read before that kernel ran is an input tensor;
//   4. a movement root that a stored tensor holds row-major needs no kernel; a
//      transpose does;
//   5. a graph with a leaf that is no tensor gets no kernel.
// Values compare byte for byte with a host reference.
#include "../src/thvm.c"
#include "test.h"

#define R 3
#define C 4

static f32 as[R * C], bs[R * C];

static Term leaf(u32 rows, u32 cols, f32 const *data) {
  Shape s = {0};
  s.ndim    = 2;
  s.dims[0] = rows;
  s.dims[1] = cols;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, (u64)rows * cols * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term transpose(Term t) {
  u32 perm[2] = { 1, 0 };
  return uop_permute(t, 2, perm);
}

// `t` padded by one row of zeros above, cut to its first `rows` rows.
static Term shifted_down(Term t, u32 rows) {
  u32 pad[4] = { 1, 0, 0, 0 }, cut[4] = { 0, rows, 0, C };
  return uop_shrink(uop_pad(t, 2, pad), 2, cut);
}

// The entry of the kernel that computed `out`, materialized but not yet run.
static KernelEntry *kernel_of(Term out) {
  Term t = term_resolve(out);
  CHECK_EQ(term_tag(t), TAG_UOP);
  CHECK_EQ(term_ext(t), UOP_KERNEL);
  return &KERNELS[term_val(heap_read(term_val(t) + 1))];
}

static void check_inputs(KernelEntry const *ke, u32 n, Term const *want) {
  CHECK_EQ(ke->n_inputs, n);
  CHECK_EQ(ke->cached_lift.n_inputs, n);
  for (u32 i = 0; i < n && i < ke->n_inputs; i++) {
    CHECK_EQ(ke->input_tids[i], (u32)term_val(want[i]));
    CHECK_EQ(uop_buffer_inst_get(ke->cached_lift.in_bufs[i]), i + 1);
  }
}

static void realize_check(Term root, f32 const *want, u32 n) {
  Term done = term_resolve(thvm_realize(root));
  CHECK_EQ(term_tag(done), TAG_TEN);
  f32 got[R * C] = {0};
  CPU_BACKEND.buf_read(TENS[term_val(done)].buf_id, got, (u64)n * sizeof(f32));
  CHECK(memcmp(got, want, n * sizeof(f32)) == 0);
}

static void test_first_read_order(void) {
  Term a = leaf(R, C, as), b = leaf(C, R, bs), read[2] = { b, a };
  // b transposed, then a, then b again.
  Term sum = uop_binary(UOP_ADD, uop_binary(UOP_MUL, transpose(b), a), transpose(b));
  check_inputs(kernel_of(thvm_materialize(sum)), 2, read);
  f32 want[R * C];
  for (u32 r = 0; r < R; r++) {
    for (u32 c = 0; c < C; c++) {
      want[r * C + c] = bs[c * R + r] * as[r * C + c] + bs[c * R + r];
    }
  }
  realize_check(uop_binary(UOP_ADD, uop_binary(UOP_MUL, transpose(b), a), transpose(b)), want, R * C);
}

static void test_folded_read_leaves_no_slot(void) {
  Term a = leaf(1, C, as), b = leaf(R, C, bs), read[1] = { a };
  // The one row kept of the padded b is padding.
  Term sum = uop_binary(UOP_ADD, shifted_down(b, 1), a);
  check_inputs(kernel_of(thvm_materialize(sum)), 1, read);
  realize_check(uop_binary(UOP_ADD, shifted_down(b, 1), a), as, C);
  // With two rows kept, b is read.
  Term a2 = leaf(2, C, as), both[2] = { b, a2 };
  check_inputs(kernel_of(thvm_materialize(uop_binary(UOP_ADD, shifted_down(b, 2), a2))), 2, both);
  // The slots after a folded one move down together, those of one shape too.
  Term c = leaf(1, C, bs), rest[2] = { a, c };
  sum    = uop_binary(UOP_ADD, shifted_down(b, 1), uop_binary(UOP_ADD, uop_binary(UOP_MUL, a, a), c));
  check_inputs(kernel_of(thvm_materialize(sum)), 2, rest);
  f32 want[C];
  for (u32 i = 0; i < C; i++) {
    want[i] = as[i] * as[i] + bs[i];
  }
  realize_check(uop_binary(UOP_ADD, shifted_down(b, 1), uop_binary(UOP_ADD, uop_binary(UOP_MUL, a, a), c)), want, C);
}

static void test_kernel_output_is_an_input(void) {
  Term a = leaf(R, C, as), b = leaf(R, C, bs);
  Term k1 = thvm_materialize(uop_binary(UOP_ADD, a, b));
  Term read[2] = { heap_read(term_val(term_resolve(k1))), a };
  Term k2 = thvm_materialize(uop_binary(UOP_MUL, k1, a));
  CHECK(kernel_of(k2) != kernel_of(k1));
  check_inputs(kernel_of(k2), 2, read);
  f32 want[R * C];
  for (u32 i = 0; i < R * C; i++) {
    want[i] = (as[i] + bs[i]) * as[i];
  }
  realize_check(k2, want, R * C);
}

static void test_stored_root(void) {
  Term a       = leaf(R, C, as);
  u32  before  = KERNELS_NEXT;
  u32  flat[1] = { R * C };
  Term same    = term_resolve(thvm_materialize(uop_reshape(a, 1, flat)));
  CHECK_EQ(term_tag(same), TAG_TEN);
  CHECK_EQ(TENS[term_val(same)].buf_id, TENS[term_val(a)].buf_id);
  CHECK_EQ(KERNELS_NEXT, before);
}

static void test_unbound_leaf(void) {
  u32  before = KERNELS_NEXT;
  Term var    = term_new(0, TAG_VAR, 0, heap_alloc(1));
  Term sum    = uop_binary(UOP_ADD, leaf(R, C, as), var);
  CHECK_EQ(thvm_materialize(sum), sum);
  CHECK_EQ(KERNELS_NEXT, before);
}

int main(void) {
  setenv("DEV", "cpu", 1);
  thvm_init();
  for (u32 i = 0; i < R * C; i++) {
    as[i] = (f32)(i + 1);
    bs[i] = (f32)(100 - 3 * (i32)i);
  }
  TEST_BEGIN("kernel-inputs/first-read-order");
  test_first_read_order();
  TEST_BEGIN("kernel-inputs/folded-read-leaves-no-slot");
  test_folded_read_leaves_no_slot();
  TEST_BEGIN("kernel-inputs/kernel-output-is-an-input");
  test_kernel_output_is_an_input();
  TEST_BEGIN("kernel-inputs/stored-root");
  test_stored_root();
  TEST_BEGIN("kernel-inputs/unbound-leaf");
  test_unbound_leaf();
  thvm_free();
  TEST_REPORT();
}
