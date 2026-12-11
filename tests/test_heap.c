// test_heap.c - flat heap allocator, read/set, take, subst_var.

#include "../src/thvm.c"
#include "test.h"

int main(void) {
  thvm_heap_request_perm_cells(1u << 20);
  thvm_init();

  TEST_BEGIN("heap/alloc-bumps-and-returns-distinct-locs");
  u64 base = HEAP_NEXT;
  u64 a = heap_alloc(2);
  u64 b = heap_alloc(3);
  CHECK(base != 0);   // loc 0 reads as "none", so no node lives there
  CHECK_EQ(a, base);
  CHECK_EQ(b, base + 2);
  CHECK_EQ(HEAP_NEXT, base + 5);

  TEST_BEGIN("heap/set-then-read");
  Term t1 = term_new(0, TAG_LAM, 0, 42);
  Term t2 = term_new(0, TAG_VAR, 0, 7);
  heap_set(a + 0, t1);
  heap_set(a + 1, t2);
  CHECK_EQ(heap_read(a + 0), t1);
  CHECK_EQ(heap_read(a + 1), t2);

  TEST_BEGIN("heap/subst_var-sets-sub-flag");
  Term value = term_new(0, TAG_ERA, 0, 0);
  heap_subst_var(b, value);
  Term cell = heap_read(b);
  CHECK_EQ(term_sub_get(cell), 1);
  CHECK_EQ(term_tag(cell),     TAG_ERA);

  // The permanent tail holds a proof run's trace; the next run starts it over.
  TEST_BEGIN("heap/perm-reset-hands-out-the-tail-from-its-start");
  u64 p1 = heap_perm_alloc(4);
  u64 p2 = heap_perm_alloc(4);
  CHECK(p1 != 0);
  CHECK_EQ(p2, p1 + 4);
  heap_perm_reset();
  CHECK_EQ(heap_perm_alloc(4), p1);

  thvm_free();
  TEST_REPORT();
}
