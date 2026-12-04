// test_gc_deep.c -- a collection moves a 100,000-deep term on a 1 MB stack.
//
// The evacuator walks each root depth first.  With one C frame per level the
// walk overflowed FindProof's 8 MB stack on a deep critical pair as soon as a
// collection ran (test_atp_deep_cp under THVM_ATP_GC_STRESS=1), so its frames
// live on the heap; the moved cells keep the order the recursive walk gave.
#include "../src/thvm.c"
#include "test.h"
#include "atp/deep_stack.h"

enum { L_LEAF = 1, L_F = 2 };

static Term num(u32 v) {
  return term_new(0, TAG_NUM, DT_INT32, v);
}

static Term g_root;

static void collect_root(void *arg) {
  (void)arg;
  Term roots[1] = { g_root };
  gc_collect(roots, 1);
  g_root = roots[0];
}

int main(void) {
  thvm_init();

  TEST_BEGIN("gc-deep/spine-moves-on-a-small-stack");
  {
    Term t = term_new_ctr(L_LEAF, NULL, 0u);
    for (u32 k = 0; k < DEEP_LEVELS; k++) {
      Term kids[2] = { t, num(k) };
      t = term_new_ctr(L_F, kids, 2u);
    }
    g_root = t;
    u64 from = gc_from_start();
    deep_stack_run(DEEP_STACK_BYTES, collect_root, NULL);
    CHECK(gc_from_start() != from);
    u32 depth = 0;
    u32 ok    = 1;
    Term u    = g_root;
    while (term_tag(u) == TAG_CTR && term_ext(u) == L_F) {
      u64 loc = term_val(u);
      if (loc < gc_from_start() || loc >= gc_from_end() ||
          term_ctr_at(u, 1) != num(DEEP_LEVELS - 1u - depth)) {
        ok = 0;
      }
      u = term_ctr_at(u, 0);
      depth++;
    }
    CHECK_EQ(depth, DEEP_LEVELS);
    CHECK(ok);
    CHECK(term_tag(u) == TAG_CTR && term_ext(u) == L_LEAF);
  }

  TEST_BEGIN("gc-deep/depth-first-layout");
  {
    // f(f(f(a, 3), 1), f(b, 2)): the left subterm moves whole, its own child
    // included, before the right one, as the recursive walk placed it.
    Term a      = term_new_ctr(L_LEAF, NULL, 0u);
    Term b      = term_new_ctr(L_LEAF, NULL, 0u);
    Term ll2[2] = { a, num(3) };
    Term ll     = term_new_ctr(L_F, ll2, 2u);
    Term l2[2]  = { ll, num(1) };
    Term r2[2]  = { b, num(2) };
    Term l      = term_new_ctr(L_F, l2, 2u);
    Term r      = term_new_ctr(L_F, r2, 2u);
    Term t2[2]  = { l, r };
    g_root = term_new_ctr(L_F, t2, 2u);
    collect_root(NULL);
    Term nl  = term_ctr_at(g_root, 0);
    Term nll = term_ctr_at(nl, 0);
    Term nr  = term_ctr_at(g_root, 1);
    CHECK(term_val(g_root) < term_val(nl));
    CHECK(term_val(nl) < term_val(nll));
    CHECK(term_val(nll) < term_val(nr));
    CHECK(term_ctr_at(nll, 1) == num(3));
    CHECK(term_ctr_at(nl, 1) == num(1));
    CHECK(term_ctr_at(nr, 1) == num(2));
  }

  TEST_REPORT();
}
