// test_heap_recovery.c -- verify thvm_heap_exhaust_jmp / thvm_fatal
// longjmp recovery path.  Replaces the historical exit(1) on heap
// exhaust with a longjmp back to a caller-registered setjmp, so a
// LibraryLink entry (thvm_wl_atp_run_proof) can return
// LIBRARY_FUNCTION_ERROR instead of orphaning WolframKernel.
//
// See feedback_wolframscript_oom_risk.md for the failure scenario
// this prevents.

#include "../src/thvm.c"
#include "test.h"
#include <setjmp.h>

static Term app(Term f, Term x) {
  u64 loc = heap_alloc(2);
  heap_set(loc, f);
  heap_set(loc + 1, x);
  return term_new(0, TAG_APP, 0, loc);
}

static Term identity(void) {
  u64 loc = heap_alloc(1);
  heap_set(loc, term_new(0, TAG_VAR, 0, loc));
  return term_new(0, TAG_LAM, 0, loc);
}

static Term num(u32 v) {
  return term_new(0, TAG_NUM, DT_INT32, v);
}

// wnf `t` with the fatal hook armed, putting WNF_S_POS back after a fatal as
// a WL entry's THVM_WL_RECOVER does; 1 when it stopped with one.
static int wnf_stops(Term t) {
  jmp_buf jb;
  u32 s_pos = WNF_S_POS;
  thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted   = 0;
  if (setjmp(jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    WNF_S_POS = s_pos;
    return 1;
  }
  (void)wnf(t);
  thvm_heap_exhaust_jmp = NULL;
  return 0;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("heap/recovery/exit-path-when-no-hook");
  // With thvm_heap_exhaust_jmp == NULL (default), heap_alloc on
  // exhaust would exit(1).  We can't test that path here without
  // killing the test process; the legacy behaviour is just verified
  // by reading the source (heap_alloc only exits when the hook is
  // NULL).  Sentinel: confirm the hook starts NULL.
  CHECK_EQ(thvm_heap_exhaust_jmp, NULL);
  CHECK_EQ(thvm_heap_exhausted, 0);

  TEST_BEGIN("heap/recovery/longjmp-fires-on-exhaust");
  // Install the recovery target, then attempt an allocation larger
  // than the entire heap.  heap_alloc should detect at+size > cap
  // and longjmp back here.
  jmp_buf jb;
  u64 next_before = HEAP_NEXT;
  thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted   = 0;
  int landed_from_longjmp = 0;
  if (setjmp(jb) != 0) {
    landed_from_longjmp = 1;
  } else {
    // First setjmp pass: trigger heap exhaust.  Asking for
    // 2 * thvm_heap_cells() guarantees at + size > cap regardless
    // of current HEAP_NEXT, even if other allocs ran before.
    (void)heap_alloc(2 * thvm_heap_cells());
    // If we reach here without longjmp, the recovery failed --
    // exit(1) would have been called in the buggy version.
  }
  CHECK_EQ(landed_from_longjmp, 1);
  CHECK_EQ(thvm_heap_exhausted, 1);
  thvm_heap_exhaust_jmp = NULL;

  TEST_BEGIN("heap/recovery/refused-request-takes-nothing");
  // A caught exhaust leaves the heap usable: HEAP_NEXT past the cap refused
  // every later allocation, however small.
  CHECK_EQ(HEAP_NEXT, next_before);
  CHECK_EQ(heap_alloc(2), next_before);

  TEST_BEGIN("heap/recovery/thvm_fatal-respects-hook");
  // thvm_fatal is the unified OOM recovery helper used by acp_pack,
  // dt index pools, mnf rule cache, etc.  Same longjmp path as
  // heap_alloc.  Verify it longjmps when the hook is set.
  thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted   = 0;
  int landed_from_fatal = 0;
  if (setjmp(jb) != 0) {
    landed_from_fatal = 1;
  } else {
    thvm_fatal("synthetic test OOM -- expect longjmp");
  }
  CHECK_EQ(landed_from_fatal, 1);
  CHECK_EQ(thvm_heap_exhausted, 1);
  thvm_heap_exhaust_jmp = NULL;

  // A cyclic spine, as an APP whose function cell was never written (word 0
  // is APP at loc 0), and a spine deeper than the WNF stack stop through
  // thvm_fatal, where they wrote past the stack and crashed the WL kernel.
  TEST_BEGIN("heap/recovery/cyclic-spine-stops");
  {
    u64  loc = heap_alloc(2);
    Term cyc = term_new(0, TAG_APP, 0, loc);
    heap_set(loc, cyc);
    heap_set(loc + 1, num(7));
    CHECK_EQ(wnf_stops(cyc), 1);
  }

  TEST_BEGIN("heap/recovery/spine-deeper-than-the-stack-stops");
  {
    Term t = identity();
    for (u32 i = 0; i < WNF_CAP + 8; i++) {
      t = app(t, num(i));
    }
    CHECK_EQ(wnf_stops(t), 1);
  }

  TEST_BEGIN("heap/recovery/wnf-runs-after-a-stopped-spine");
  {
    Term r = wnf(app(identity(), num(5)));
    CHECK(term_tag(r) == TAG_NUM);
    CHECK_EQ(term_val(r), 5);
    CHECK_EQ(WNF_S_POS, 0);
  }

  thvm_free();
  TEST_REPORT();
}
