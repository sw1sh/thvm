// test_reduce_ranges.c - a kernel's REDUCE holds the ranges it loops, tinygrad's
// REDUCE.src[1:] (schedule/indexing.py:107-113), and every opt rewrites them
// with the leaves of the body.

#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"

#define NI 4
#define NJ 8
#define NK 6

static Term kc(u32 v) { return uop_const(DT_INT32, v); }

static Term scaled_sum(Term hi, u32 k, Term lo) {
  return uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, hi, kc(k)), lo);
}

static Term buffer(u32 inst, u32 n) {
  return uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &n, inst);
}

// out[i] = sum_j x[i,j] * max_k y[i,j,k]
static Term nested_root(void) {
  Term i = uop_range(0, KAX_LOOP, NI), j = uop_range(1, KAX_REDUCE, NJ), k = uop_range(2, KAX_REDUCE, NK);
  Term ij  = scaled_sum(i, NJ, j);
  Term max = uop_reduce_ranges(REDUCE_MAX, 1, &k, uop_index_e(buffer(2, NI * NJ * NK), scaled_sum(ij, NK, k)));
  Term sum = uop_reduce_ranges(REDUCE_SUM, 1, &j, uop_binary(UOP_MUL, uop_index_e(buffer(1, NI * NJ), ij), max));
  return uop_store(buffer(0, NI), i, sum);
}

static Term sum_of(Term root) { return heap_read(term_val(root) + 2); }
static Term max_of(Term root) { return heap_read(term_val(uop_reduce_src(sum_of(root))) + 1); }

// Every RANGE a REDUCE under `root` holds is the leaf its body reads.
static int slots_match_leaves(Term root) {
  Term reds[2] = { sum_of(root), max_of(root) };
  for (u32 r = 0; r < 2; r++) {
    Term rng = uop_reduce_range(reds[r], 0);
    if (ru_find_axis_range(uop_reduce_src(reds[r]), uop_range_axis_id(rng)) != rng) {
      return 0;
    }
  }
  return 1;
}

static u32 tensor2(u32 a, u32 b) {
  Shape s = {0};
  s.ndim = 2;
  s.dims[0] = a;
  s.dims[1] = b;
  return tensor_alloc(CURRENT_BACKEND, s, DT_FP32);
}

static Term rangeified(Term root) {
  bufferize_classify(root);
  run_rangeify_unified(root);
  return uop_bufferize_value(rangeify_unified_bufferize_at(bufferize_info_find(term_val(root))));
}

static void test_rangeify_builds_the_ranges(void) {
  Term x    = term_new(0, TAG_TEN, DT_FP32, tensor2(3, 5));
  u32  both[2] = { 0, 1 };
  Term red  = rangeified(uop_reduce_multi(REDUCE_SUM, 2, both, x));
  CHECK_EQ(term_ext(red), UOP_REDUCE);
  CHECK(uop_reduce_is_ranged(red));
  CHECK_EQ(uop_reduce_n_axes(red), 2);
  for (u32 i = 0; i < 2; i++) {
    Term r = uop_reduce_slot(red, i);
    CHECK_EQ(term_ext(r), UOP_RANGE);
    CHECK_EQ(uop_range_axis_type(r), KAX_REDUCE);
    CHECK_EQ(uop_range_extent(r), i == 0 ? 3 : 5);
    CHECK_EQ(uop_reduce_axis(red, i), uop_range_axis_id(r));
    CHECK(ru_find_axis_range(uop_reduce_src(red), uop_range_axis_id(r)) == r);
  }
}

static void test_rangeify_drops_extent_one_and_unread_ranges(void) {
  Term x   = term_new(0, TAG_TEN, DT_FP32, tensor2(1, 5));
  Term one = rangeified(uop_reduce(REDUCE_SUM, 0, x));
  CHECK(term_ext(one) != UOP_REDUCE);          // sum over [0, 1) is the body
  u32  wide[2] = { 7, 5 };
  Term mul = rangeified(uop_reduce(REDUCE_SUM, 0, uop_expand(x, 2, wide)));
  CHECK_EQ(term_ext(mul), UOP_MUL);            // a broadcast sum is body * 7
}

static void test_split_keeps_both_halves_in_the_owner(void) {
  Term u = uop_dag_apply_split(nested_root(), KOP_UNROLL, 1, 4);
  CHECK(u != 0);
  Term sum = sum_of(u), max = max_of(u);
  Term outer = uop_range(1, KAX_REDUCE, NJ / 4), inner = uop_range(2, KAX_UNROLL, 4);
  CHECK(uop_reduce_slot(sum, 0) == scaled_sum(outer, 4, uop_opt(inner, UOP_OPT_UNROLL, 4)));
  CHECK_EQ(uop_reduce_axis(sum, 0), 1);
  CHECK_EQ(uop_reduce_axis(max, 0), 3);        // k moved up past the inner half
  CHECK(uop_reduce_owns_split_axis(sum, 2));
  CHECK(!uop_reduce_owns_split_axis(max, 2));  // its body reads j, it does not loop it
  CHECK(slots_match_leaves(u));
}

static void test_split_twice(void) {
  Term u = uop_dag_apply_split(nested_root(), KOP_UNROLL, 1, 4);
  u = uop_dag_apply_split(u, KOP_UNROLL, 1, 2);
  CHECK(u != 0);
  CHECK(uop_reduce_owns_split_axis(sum_of(u), 2));
  CHECK(uop_reduce_owns_split_axis(sum_of(u), 3));
  CHECK_EQ(uop_reduce_axis(max_of(u), 0), 4);
  CHECK(slots_match_leaves(u));
}

static void test_group_and_global_stamp_the_slot(void) {
  Term g = uop_dag_apply_group_reduce(nested_root(), 1, 4);
  CHECK(g != 0);
  CHECK_EQ(term_ext(uop_reduce_slot(sum_of(g), 0)), UOP_OPT);
  CHECK_EQ(uop_range_axis_type(uop_reduce_range(sum_of(g), 0)), KAX_GROUP_REDUCE);
  CHECK(slots_match_leaves(g));
  Term p = uop_dag_apply_global(nested_root(), 0);
  CHECK(heap_read(term_val(p) + 1) == uop_range(0, KAX_GLOBAL, NI));
  CHECK(slots_match_leaves(p));
}

static void test_swap_and_renumber_move_the_ids(void) {
  Term s = uop_dag_apply_swap(nested_root(), 1, 2);
  CHECK_EQ(uop_reduce_axis(sum_of(s), 0), 2);
  CHECK_EQ(uop_reduce_axis(max_of(s), 0), 1);
  CHECK(slots_match_leaves(s));
  CHECK(uop_dag_apply_swap(s, 1, 2) == nested_root());

  Term from[2] = { uop_range(1, KAX_REDUCE, NJ), uop_range(2, KAX_REDUCE, NK) };
  Term to  [2] = { uop_range(7, KAX_REDUCE, NJ), uop_range(9, KAX_REDUCE, NK) };
  Term sparse = uop_substitute(nested_root(), from, to, 2);
  CHECK_EQ(uop_reduce_axis(max_of(sparse), 0), 9);
  // The inner REDUCE's axis comes before the outer one's, as renumber_range
  // numbers a tinygrad kernel's, whatever the ids were.
  Term dense = uop_dag_renumber_axes(sparse);
  CHECK_EQ(uop_reduce_axis(max_of(dense), 0), 1);
  CHECK_EQ(uop_reduce_axis(sum_of(dense), 0), 2);
  CHECK(slots_match_leaves(dense));
  CHECK(uop_dag_renumber_axes(nested_root()) == dense);
  CHECK(uop_dag_renumber_axes(dense) == dense);
}

// out[i] = sum_j (max_k y[i,j,k] * max_k y[NI-1-i,j,k]): one MAX inlined at two
// indices, both copies over k's range.
static Term twin_root(void) {
  Term i = uop_range(0, KAX_LOOP, NI), j = uop_range(1, KAX_REDUCE, NJ), k = uop_range(2, KAX_REDUCE, NK);
  Term mirror = uop_int_binary(UOP_ISUB, kc(NI - 1), i);
  Term maxs[2];
  for (u32 t = 0; t < 2; t++) {
    Term ij = scaled_sum(t == 0 ? i : mirror, NJ, j);
    maxs[t] = uop_reduce_ranges(REDUCE_MAX, 1, &k, uop_index_e(buffer(1, NI * NJ * NK), scaled_sum(ij, NK, k)));
  }
  Term sum = uop_reduce_ranges(REDUCE_SUM, 1, &j, uop_binary(UOP_MUL, maxs[0], maxs[1]));
  return uop_store(buffer(0, NI), i, sum);
}

static void test_each_reduce_owns_its_axes(void) {
  CHECK(uop_dag_own_reduce_axes(nested_root()) == nested_root());
  Term own  = uop_dag_renumber_axes(uop_dag_own_reduce_axes(twin_root()));
  Term body = uop_reduce_src(sum_of(own));
  Term a = heap_read(term_val(body) + 0), b = heap_read(term_val(body) + 1);
  CHECK_EQ(uop_reduce_axis(sum_of(own), 0), 3);
  CHECK_EQ(uop_reduce_axis(a, 0) + uop_reduce_axis(b, 0), 1 + 2);
  for (u32 t = 0; t < 2; t++) {
    Term red = t == 0 ? a : b;
    Term rng = uop_reduce_range(red, 0);
    CHECK(ru_find_axis_range(uop_reduce_src(red), uop_range_axis_id(rng)) == rng);
    CHECK(ru_find_axis_range(uop_reduce_src(red), 3 - uop_range_axis_id(rng)) == 0);
  }
  // An AFTER root keeps its stores, each with axes of its own.
  Term after = uop_after(twin_root(), nested_root());
  Term split = uop_dag_own_reduce_axes(after);
  CHECK(uop_after_after_node(split) == nested_root());
  CHECK(uop_after_node(split) == uop_dag_own_reduce_axes(twin_root()));
}

// The slots are no shape positions: a SUM of a SUM keeps its two REDUCEs, and
// each keeps its id.
static void test_same_kind_nest_is_not_merged(void) {
  Term j = uop_range(3, KAX_REDUCE, NJ), k = uop_range(5, KAX_REDUCE, NK);
  Term x     = uop_index_e(buffer(1, NJ * NK), scaled_sum(j, NK, k));
  Term inner = uop_reduce_ranges(REDUCE_SUM, 1, &k, x);
  Term outer = uop_reduce_ranges(REDUCE_SUM, 1, &j, inner);
  CHECK(uop_reduce_src(outer) == inner);
  CHECK_EQ(uop_reduce_axis(outer, 0), 3);
  CHECK_EQ(uop_reduce_axis(inner, 0), 5);
}

// out[i] = sum over r of sum_j x[j] * (r + 1), or of x[i, j] when `rows`: `n`
// REDUCEs in one kernel, each over its own axis r + 1.
static Term many_root(u32 n, int rows) {
  Term i   = uop_range(0, KAX_LOOP, NI);
  Term sum = 0;
  for (u32 r = 0; r < n; r++) {
    Term j    = uop_range(r + 1, KAX_REDUCE, NJ);
    Term x    = uop_index_e(buffer(1, NI * NJ), rows ? scaled_sum(i, NJ, j) : j);
    Term each = uop_reduce_ranges(REDUCE_SUM, 1, &j, uop_binary(UOP_MUL, x, uop_const(DT_FP32, (f32)(r + 1))));
    sum       = r == 0 ? each : uop_binary(UOP_ADD, sum, each);
  }
  return uop_store(buffer(0, NI), i, sum);
}

static void test_a_kernel_holds_any_number_of_reduces(void) {
  u32 n = 40;
  for (int rows = 0; rows < 2; rows++) {
    FILE *fp = tmpfile();
    cg_render_uop_kernel_c_root(many_root(n, rows), "k", fp);
    long  len = ftell(fp);
    char *src = (char *)calloc(1, (size_t)len + 1);
    rewind(fp);
    CHECK_EQ(fread(src, 1, (size_t)len, fp), (size_t)len);
    fclose(fp);
    for (u32 r = 1; r <= n; r++) {
      char decl[32];
      snprintf(decl, sizeof decl, "float _acc%u = ", r);
      CHECK(strstr(src, decl) != NULL);
    }
    free(src);
  }
}

static void test_a_full_axis_list_keeps_the_output_axes(void) {
  u32 ids[8], types[8], exts[8];
  for (int rows = 0; rows < 2; rows++) {
    for (u32 cap = 1; cap <= 8; cap++) {
      CHECK_EQ(uop_dag_collect_axes(many_root(40, rows), ids, types, exts, cap), cap);
      CHECK_EQ(ids[0], 0);
      CHECK_EQ(types[0], KAX_LOOP);
      CHECK_EQ(exts[0], NI);
    }
  }
  Term ij = scaled_sum(uop_range(0, KAX_LOOP, NI), NJ, uop_range(1, KAX_LOOP, NJ));
  Term cp = uop_store(buffer(0, NI * NJ), ij, uop_index_e(buffer(1, NI * NJ), ij));
  CHECK_EQ(uop_dag_collect_axes(cp, ids, types, exts, 2), 2);
  CHECK_EQ(uop_dag_collect_axes(cp, ids, types, exts, 1), 0);
}

int main(void) {
  thvm_init();
  TEST_BEGIN("reduce-ranges/rangeify-builds-the-ranges");
  test_rangeify_builds_the_ranges();
  TEST_BEGIN("reduce-ranges/rangeify-drops-extent-one-and-unread-ranges");
  test_rangeify_drops_extent_one_and_unread_ranges();
  TEST_BEGIN("reduce-ranges/split-keeps-both-halves-in-the-owner");
  test_split_keeps_both_halves_in_the_owner();
  TEST_BEGIN("reduce-ranges/split-twice");
  test_split_twice();
  TEST_BEGIN("reduce-ranges/group-and-global-stamp-the-slot");
  test_group_and_global_stamp_the_slot();
  TEST_BEGIN("reduce-ranges/swap-and-renumber-move-the-ids");
  test_swap_and_renumber_move_the_ids();
  TEST_BEGIN("reduce-ranges/each-reduce-owns-its-axes");
  test_each_reduce_owns_its_axes();
  TEST_BEGIN("reduce-ranges/a-kernel-holds-any-number-of-reduces");
  test_a_kernel_holds_any_number_of_reduces();
  TEST_BEGIN("reduce-ranges/a-full-axis-list-keeps-the-output-axes");
  test_a_full_axis_list_keeps_the_output_axes();
  TEST_BEGIN("reduce-ranges/same-kind-nest-is-not-merged");
  test_same_kind_nest_is_not_merged();
  thvm_free();
  TEST_REPORT();
}
