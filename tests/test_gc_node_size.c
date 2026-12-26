// test_gc_node_size.c -- a Cheney collection moves every live node whole.
//
// term_cells tells the evacuator how many cells a node owns; a tag it has no
// case for is treated as an atom and left in from-space.  Each case roots one
// node, or one wnf frame through WNF_LAST_STACK, collects, overwrites the
// from-space it left, and reads the moved cells.
#include "../src/thvm.c"
#include "test.h"

static Term num(u32 v) {
  return term_new(0, TAG_NUM, DT_INT32, v);
}

static void scribble(u64 lo, u64 hi) {
  for (u64 i = lo; i < hi; i++) {
    HEAP[i] = num(0xBAD);
  }
}

// Collect with `t` as the only root (frame = 0) or as the only WNF_LAST_STACK
// entry (frame = 1); returns the moved term.
static Term collect_one(Term t, int frame) {
  u64  lo       = gc_from_start();
  u64  hi       = HEAP_NEXT;
  Term roots[1] = { t };
  if (frame) {
    WNF_LAST_STACK[0]  = t;
    WNF_LAST_STACK_LEN = 1;
    gc_collect(NULL, 0);
    t = WNF_LAST_STACK[0];
    WNF_LAST_STACK_LEN = 0;
  } else {
    gc_collect(roots, 1);
    t = roots[0];
  }
  scribble(lo, hi);
  return t;
}

static int cells_are(Term t, u32 n, u32 first) {
  for (u32 i = 0; i < n; i++) {
    if (HEAP[term_val(t) + i] != num(first + i)) {
      return 0;
    }
  }
  return 1;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("gc-node-size/dsu-moves-whole");
  Term dsu = collect_one(term_new_dsu(num(1), num(2), num(3)), 0);
  CHECK_EQ(term_tag(dsu), TAG_DSU);
  CHECK(cells_are(dsu, 3, 1));

  TEST_BEGIN("gc-node-size/ddu-moves-whole");
  Term ddu = collect_one(term_new_ddu(num(4), num(5), num(6)), 0);
  CHECK_EQ(term_tag(ddu), TAG_DDU);
  CHECK(cells_are(ddu, 3, 4));

  TEST_BEGIN("gc-node-size/dsu-label-frame-moves-its-cell");
  Term d2  = term_new_dsu(num(7), num(8), num(9));
  Term fdl = collect_one(term_new(0, TAG_F_DSU_LAB, 0, term_val(d2)), 1);
  CHECK_EQ(term_tag(fdl), TAG_F_DSU_LAB);
  CHECK(cells_are(fdl, 3, 7));

  TEST_BEGIN("gc-node-size/op2-num-frame-moves-its-cell");
  Term op2 = term_new_op2(OP_ADD, num(10), num(11));
  Term fop = collect_one(term_new(0, TAG_F_OP2_NUM, OP_ADD, term_val(op2)), 1);
  CHECK_EQ(term_tag(fop), TAG_F_OP2_NUM);
  CHECK_EQ(term_ext(fop), OP_ADD);
  CHECK(cells_are(fop, 2, 10));

  TEST_BEGIN("gc-node-size/uop-child-frame-sizes-its-parent");
  Term add = uop_binary(UOP_ADD, term_new(0, TAG_TEN, DT_FP32, 1),
                        term_new(0, TAG_TEN, DT_FP32, 2));
  u32  ext = 1u | ((u32)UOP_ADD << 8);
  Term fuc = collect_one(term_new(0, TAG_F_UOP_CHILD, ext, term_val(add)), 1);
  CHECK_EQ(term_tag(fuc), TAG_F_UOP_CHILD);
  CHECK_EQ(term_ext(fuc), ext);
  CHECK_EQ(HEAP[term_val(fuc) + 0], term_new(0, TAG_TEN, DT_FP32, 1));
  CHECK_EQ(HEAP[term_val(fuc) + 1], term_new(0, TAG_TEN, DT_FP32, 2));

  TEST_BEGIN("gc-node-size/int64-const-moves-both-cells");
  Term wc = collect_one(uop_const64(DT_INT64, (5ULL << 32) | 7), 0);
  i64  wv = 0;
  CHECK(uop_const_int(wc, &wv));
  CHECK_EQ(wv, (i64)((5ULL << 32) | 7));
  Term fc = collect_one(uop_const_of(DT_FP64, 0.1), 0);
  f64  fv = 0;
  CHECK(uop_const_float(fc, &fv) && fv == 0.1);

  TEST_BEGIN("gc-node-size/index-keeps-every-axis");
  Term irs[2] = { uop_range(0, KAX_LOOP, 3), uop_range(1, KAX_LOOP, 5) };
  Term ist    = uop_bufferize_new(uop_const(DT_FP32, 7), UOP_SCOPE_GLOBAL, 1, 2, irs);
  Term ixs[2] = { uop_const(DT_INT32, 2), irs[1] };
  Term ic     = collect_one(uop_index(ist, 2, ixs), 0);
  CHECK_EQ(term_ext(ic), UOP_INDEX);
  CHECK_EQ(uop_index_n(ic), 2);
  CHECK_EQ(term_ext(heap_read(term_val(ic))), UOP_BUFFERIZE);
  CHECK_EQ(term_val(heap_read(term_val(uop_index_at(ic, 0)))), 2);
  CHECK_EQ(uop_range_extent(uop_index_at(ic, 1)), 5);

  // Loc 0 reads as "none" (an unbound book binder, assign_fire_claim), so no
  // node may live there: not the first allocation, nor the first cell a
  // collection evacuates into the lower semi-space.
  TEST_BEGIN("gc/loc-0-is-never-a-node");
  gc_init(thvm_heap_cells() / 2);
  Term first   = term_new_op2(OP_ADD, num(1), num(2));
  Term held[1] = { first };
  CHECK(term_val(first) != 0);
  gc_collect(held, 1);
  gc_collect(held, 1);
  CHECK_EQ(gc_from_start(), 0);
  CHECK(term_val(held[0]) != 0);
  CHECK(cells_are(held[0], 2, 1));

  // The index simplifier's certificate is read after the realizes it spans,
  // so a collection moves the nodes its steps name (uop/cert.c).
  TEST_BEGIN("gc/certificate-steps-move");
  Term crange = uop_range(0, KAX_LOOP, 8);
  uop_cert_begin();
  uop_int_binary(UOP_IMUL, crange, uop_const(DT_INT32, 1));
  uop_cert_end();
  u64 clo = gc_from_start();
  u64 chi = HEAP_NEXT;
  gc_collect(NULL, 0);
  scribble(clo, chi);
  CHECK_EQ(uop_cert_len, 1);
  UopCertStep cs = uop_cert_steps[0];
  CHECK(term_tag(cs.a) == TAG_UOP && term_ext(cs.a) == UOP_RANGE && cs.result == cs.a);
  CHECK_EQ(term_val(heap_read(term_val(cs.a) + 2)), 8);
  CHECK(term_tag(cs.b) == TAG_UOP && term_ext(cs.b) == UOP_CONST);
  CHECK_EQ(term_val(heap_read(term_val(cs.b))), 1);

  thvm_free();
  TEST_REPORT();
}
