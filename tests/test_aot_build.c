// tests/test_aot_build.c
//
// Phase 4 iter E1: smoke-test thvm_aot_compile_to_dylib.
//
// Builds a trivial def in BOOK_HEAP, calls compile_to_dylib, and
// checks the returned dylib path actually exists + is non-empty.
// Doesn't dlopen or invoke yet -- iter E2 adds that and verifies
// running it produces the expected NUM result.

#include "../src/thvm.c"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>

static u32 build_trivial_def(u32 slot) {
  // TLam[x, TMatChain[<|0 -> NUM(42), 1 -> NUM(43)|>,
  //                   TLam[ig, NUM(99)]][x]]
  // Same shape as test_aot_e2e's first test: input NUM(0)/NUM(1)/NUM(99)
  // -> NUM(42)/NUM(43)/NUM(99).

  Term n42 = term_new(0, TAG_NUM, DT_INT32, 42);
  Term n43 = term_new(0, TAG_NUM, DT_INT32, 43);
  Term n99 = term_new(0, TAG_NUM, DT_INT32, 99);

  u64 lam_ig_loc = book_alloc(1);
  book_set(lam_ig_loc, n99);
  Term def_lam = term_new(0, TAG_LAM, 0, lam_ig_loc);

  u64 mat_inner_loc = book_alloc(2);
  book_set(mat_inner_loc + 0, n43);
  book_set(mat_inner_loc + 1, def_lam);
  Term mat_inner = term_new(0, TAG_MAT, 1, mat_inner_loc);

  u64 mat_outer_loc = book_alloc(2);
  book_set(mat_outer_loc + 0, n42);
  book_set(mat_outer_loc + 1, mat_inner);
  Term mat_outer = term_new(0, TAG_MAT, 0, mat_outer_loc);

  u64 lam_x_loc = book_alloc(1);
  Term var_x   = term_new(0, TAG_VAR, 0, lam_x_loc);
  u64 app_loc  = book_alloc(2);
  book_set(app_loc + 0, mat_outer);
  book_set(app_loc + 1, var_x);
  Term app     = term_new(0, TAG_APP, 0, app_loc);
  book_set(lam_x_loc, app);
  Term lam_x   = term_new(0, TAG_LAM, 0, lam_x_loc);

  DEFS[slot] = lam_x;
  return slot;
}

static Term node2(u32 tag, u32 ext, Term a, Term b) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, a);
  heap_set(loc + 1, b);
  return term_new(0, tag, ext, loc);
}

static Term num(u32 n) {
  return term_new(0, TAG_NUM, DT_INT32, n);
}

// Seals as the Wolfram bridge does: a binder used twice gets a dup.
static Term lam(u64 loc, Term body) {
  heap_set(loc, body);
  return term_new(0, TAG_LAM, lam_seal_ext_with_auto_dup(loc, 0), loc);
}

// n |-> match n
static u32 def_match(u32 slot, Term match) {
  u64 n = heap_alloc(1);
  thvm_def_register(slot, lam(n, node2(TAG_APP, 0, match, term_new(0, TAG_VAR, 0, n))));
  return slot;
}

// 0 -> 0, 1 -> 1, k -> fib(k - 1) + fib(k - 2)
static u32 build_fib_def(u32 slot) {
  Term self = term_new(0, TAG_REF, slot, 0);
  u64  k    = heap_alloc(1);
  Term var  = term_new(0, TAG_VAR, 0, k);
  Term fib1 = node2(TAG_APP, 0, self, node2(TAG_OP2, OP_SUB, var, num(1)));
  Term fib2 = node2(TAG_APP, 0, self, node2(TAG_OP2, OP_SUB, var, num(2)));
  Term rest = lam(k, node2(TAG_OP2, OP_ADD, fib1, fib2));
  return def_match(slot, node2(TAG_MAT, 0, num(0), node2(TAG_MAT, 1, num(1), rest)));
}

// 0 -> 1, k -> down(k - 1) + down(0), so n -> n + 1: every level parks a task.
static u32 build_down_def(u32 slot) {
  Term self = term_new(0, TAG_REF, slot, 0);
  u64  k    = heap_alloc(1);
  Term next = node2(TAG_APP, 0, self, node2(TAG_OP2, OP_SUB, term_new(0, TAG_VAR, 0, k), num(1)));
  Term zero = node2(TAG_APP, 0, self, num(0));
  return def_match(slot, node2(TAG_MAT, 0, num(1), lam(k, node2(TAG_OP2, OP_ADD, next, zero))));
}

// 0 -> 0, k -> endless(k) + endless(k)
static u32 build_endless_def(u32 slot) {
  Term self = term_new(0, TAG_REF, slot, 0);
  u64  k    = heap_alloc(1);
  Term var  = term_new(0, TAG_VAR, 0, k);
  Term rest = lam(k, node2(TAG_OP2, OP_ADD, node2(TAG_APP, 0, self, var), node2(TAG_APP, 0, self, var)));
  return def_match(slot, node2(TAG_MAT, 0, num(0), rest));
}

// n |-> (0 -> 7, _ -> 9)(n) + n: a match as an operand
static u32 build_operand_def(u32 slot) {
  u64  ig    = heap_alloc(1);
  Term match = node2(TAG_MAT, 0, num(7), lam(ig, num(9)));
  u64  n     = heap_alloc(1);
  Term var   = term_new(0, TAG_VAR, 0, n);
  thvm_def_register(slot, lam(n, node2(TAG_OP2, OP_ADD, node2(TAG_APP, 0, match, var), var)));
  return slot;
}

#define PRIM_LESS_ONE 40u

static Term prim_less_one(Term *args) {
  return num((u32)term_val(wnf(args[0])) - 1);
}

// n |-> (0 -> 7, _ -> 9)(less_one(n)), a primitive that this test registers
static u32 build_prim_def(u32 slot) {
  prim_register(PRIM_LESS_ONE, prim_less_one, 1);
  u64  ig    = heap_alloc(1);
  Term match = node2(TAG_MAT, 0, num(7), lam(ig, num(9)));
  u64  n     = heap_alloc(1);
  Term less  = node2(TAG_APP, 0, term_new_pri(PRIM_LESS_ONE), term_new(0, TAG_VAR, 0, n));
  thvm_def_register(slot, lam(n, node2(TAG_APP, 0, match, less)));
  return slot;
}

static u32 num_of(Term r) {
  return term_tag(r) == TAG_NUM ? (u32)term_val(r) : ~0u;
}

static u32 run_num(const char *path, const char *name, u32 n) {
  return num_of((Term)thvm_aot_load_and_run(path, name, (u64)num(n)));
}

static u32 run_num_pooled(const char *path, const char *name, u32 threads, u32 n) {
  return num_of((Term)thvm_aot_load_and_run4_pooled(path, name, threads, (u64)num(n), 0, 0, 0));
}

// 1 when a fatal error in the run comes back to the host's frame.
static int endless_run_returns(void) {
  char *path = thvm_aot_compile_to_dylib(build_endless_def(1), "endless");
  CHECK(path != NULL);
  jmp_buf jb;
  thvm_heap_exhaust_jmp = &jb;
  if (setjmp(jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    free(path);
    return 1;
  }
  run_num(path, "endless", 1);
  thvm_heap_exhaust_jmp = NULL;
  free(path);
  return 0;
}

int main(void) {
  thvm_init();
  setvbuf(stdout, NULL, _IONBF, 0);

  TEST_BEGIN("compile_to_dylib returns a non-NULL path");
  {
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);
    free(path);
  }

  TEST_BEGIN("compile_to_dylib output file exists + is non-empty");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);
    struct stat st;
    int rc = stat(path, &st);
    CHECK_EQ(rc, 0);
    CHECK(st.st_size > 1024);   // arm64 dylib is at least a few KB
    free(path);
  }

  TEST_BEGIN("compile_to_dylib is content-addressed (cache hit)");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path1 = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path1 != NULL);

    // Second call with same shape should produce same path (cache).
    thvm_free(); thvm_init();
    u32 id2 = build_trivial_def(1);
    char *path2 = thvm_aot_compile_to_dylib(id2, "trivial");
    CHECK(path2 != NULL);
    CHECK_EQ(strcmp(path1, path2), 0);

    free(path1);
    free(path2);
  }

  TEST_BEGIN("compile_to_dylib handles invalid def_id (returns NULL)");
  {
    char *path = thvm_aot_compile_to_dylib(DEFS_CAP + 7, "nope");
    CHECK_EQ((u64)path, (u64)NULL);
  }

  TEST_BEGIN("compile_to_dylib handles unbound def_slot (returns NULL)");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(99, "unbound");
    CHECK_EQ((u64)path, (u64)NULL);
  }

  // === Load + run: end-to-end verifies the dylib actually computes
  // the right NUM result ============================================
  TEST_BEGIN("load_and_run: NUM(0) input -> NUM(42)");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);

    Term in   = term_new(0, TAG_NUM, DT_INT32, 0);
    u64  rt   = thvm_aot_load_and_run(path, "trivial", (u64)in);
    Term r    = (Term)rt;
    CHECK_EQ((u32)term_tag(r), (u32)TAG_NUM);
    CHECK_EQ((u32)term_val(r), 42u);
    free(path);
  }

  TEST_BEGIN("load_and_run: NUM(1) input -> NUM(43)");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);

    Term in   = term_new(0, TAG_NUM, DT_INT32, 1);
    u64  rt   = thvm_aot_load_and_run(path, "trivial", (u64)in);
    Term r    = (Term)rt;
    CHECK_EQ((u32)term_tag(r), (u32)TAG_NUM);
    CHECK_EQ((u32)term_val(r), 43u);
    free(path);
  }

  TEST_BEGIN("load_and_run: NUM(99) input hits default arm -> NUM(99)");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);

    Term in   = term_new(0, TAG_NUM, DT_INT32, 99);
    u64  rt   = thvm_aot_load_and_run(path, "trivial", (u64)in);
    Term r    = (Term)rt;
    CHECK_EQ((u32)term_tag(r), (u32)TAG_NUM);
    CHECK_EQ((u32)term_val(r), 99u);
    free(path);
  }

  TEST_BEGIN("load_and_run: fib (a variable used twice), serial and on two threads");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_fib_def(1), "fib");
    CHECK(path != NULL);
    u32 want[] = {0, 1, 1, 2, 3, 5, 8, 13, 21};
    for (u32 n = 0; n < 9; n++) {
      CHECK_EQ(run_num(path, "fib", n), want[n]);
    }
    CHECK_EQ(run_num_pooled(path, "fib", 2, 15), 610u);

    // No more threads for this user: the run goes on with the caller's.
    struct rlimit old, one;
    CHECK(getrlimit(RLIMIT_NPROC, &old) == 0);
    one = (struct rlimit){1, old.rlim_max};
    CHECK(setrlimit(RLIMIT_NPROC, &one) == 0);
    CHECK_EQ(run_num_pooled(path, "fib", 4, 15), 610u);
    CHECK(setrlimit(RLIMIT_NPROC, &old) == 0);
    free(path);
  }

  TEST_BEGIN("load_and_run: a recursion thousands of splits deep");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_down_def(1), "down");
    CHECK(path != NULL);
    CHECK_EQ(run_num(path, "down", 200), 201u);
    CHECK_EQ(run_num(path, "down", 5000), 5001u);
    CHECK_EQ(run_num_pooled(path, "down", 2, 5000), 5001u);
    free(path);
  }

  TEST_BEGIN("load_and_run: a run gives back the rest of its chunk");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_fib_def(1), "fib");
    CHECK(path != NULL);
    CHECK_EQ(run_num(path, "fib", 5), 5u);
    u64 before = HEAP_NEXT;
    CHECK_EQ(run_num(path, "fib", 5), 5u);
    CHECK(HEAP_NEXT - before < 4096);
    free(path);
  }

  TEST_BEGIN("load_and_run: a recursion without end returns to the host");
  {
    thvm_free(); thvm_init();
    gc_init(1u << 20);
    CHECK(endless_run_returns());   // the heap fills first
    CHECK(HEAP_NEXT <= gc_from_end());

    thvm_free(); thvm_init();
    CHECK(endless_run_returns());   // the task stack does
  }

  TEST_BEGIN("load_and_run: a match in value position");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_operand_def(1), "operand");
    CHECK(path != NULL);
    CHECK_EQ(run_num(path, "operand", 0), 7u);
    CHECK_EQ(run_num(path, "operand", 5), 14u);
    free(path);
  }

  TEST_BEGIN("load_and_run: a module evaluates with the host's evaluator");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_prim_def(1), "prim");
    CHECK(path != NULL);
    u64 itrs = ITRS;
    CHECK_EQ(run_num(path, "prim", 1), 7u);
    CHECK_EQ(run_num(path, "prim", 5), 9u);
    CHECK_EQ(run_num_pooled(path, "prim", 2, 5), 9u);
    CHECK(ITRS > itrs);
    free(path);
  }

  TEST_BEGIN("a pooled run keeps the caller's fatal-error frame");
  {
    thvm_free(); thvm_init();
    char *path = thvm_aot_compile_to_dylib(build_fib_def(1), "fib");
    jmp_buf jb;
    thvm_heap_exhaust_jmp = &jb;
    CHECK_EQ(run_num_pooled(path, "fib", 2, 10), 55u);
    CHECK(thvm_heap_exhaust_jmp == &jb);
    thvm_heap_exhaust_jmp = NULL;
    free(path);
  }

  TEST_BEGIN("a def with a term that has no compiled form is refused");
  {
    thvm_free(); thvm_init();
    thvm_def_register(1, node2(TAG_SUP, 1, num(1), term_new(0, TAG_TEN, 0, 5)));
    CHECK(thvm_aot_emit_program(1, "tensor") == NULL);
    CHECK(thvm_aot_compile_to_dylib(1, "tensor") == NULL);
  }

  TEST_BEGIN("load_and_run: bad path returns 0");
  {
    u64 rt = thvm_aot_load_and_run("/tmp/nonexistent_aot.dylib",
                                    "trivial", 0);
    CHECK_EQ(rt, 0ull);
  }

  TEST_BEGIN("load_and_run: bad symbol name returns 0");
  {
    thvm_free(); thvm_init();
    u32 id = build_trivial_def(1);
    char *path = thvm_aot_compile_to_dylib(id, "trivial");
    CHECK(path != NULL);
    u64 rt = thvm_aot_load_and_run(path, "nonexistent_sym", 0);
    CHECK_EQ(rt, 0ull);
    free(path);
  }

  TEST_REPORT();
}
