// test_realize_assign_chain.c - a chain of pending writes, each into a fresh
// buffer and reading the one before along several paths, as a chain of py
// clone()s.  wnf leaves a write stuck until its src compiles; one it met stuck
// earlier in the same realize step is not walked again (wnf_stuck), or the
// walk is exponential in the chain's length.
#include "../src/thvm.c"
#include "test.h"

static Term mk_assign(Term dst, Term src) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, dst);
  heap_set(loc + 1, src);
  return term_new(0, TAG_UOP, UOP_ASSIGN, loc);
}

static Term ten4(float v) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = 4;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  float data[4] = {v, v, v, v};
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, sizeof data);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static float first(Term t) {
  float data[4] = {0};
  CPU_BACKEND.buf_read(TENS[(u32)term_val(term_resolve(t))].buf_id, data, sizeof data);
  return data[0];
}

// x_n = x_{n-1} * 0.5 + x_{n-1} * 0.5 + x_{n-1} * 0 + 1: three reads of x_{n-1}.
static Term chain(Term x, u32 n) {
  Term half = ten4(0.5f), zero = ten4(0.0f), one = ten4(1.0f);
  for (u32 i = 0; i < n; i++) {
    Term a = uop_binary(UOP_MUL, x, half);
    Term b = uop_binary(UOP_MUL, x, half);
    Term c = uop_binary(UOP_MUL, x, zero);
    Term s = uop_binary(UOP_ADD, uop_binary(UOP_ADD, uop_binary(UOP_ADD, a, b), c), one);
    x = mk_assign(ten4(0.0f), s);
  }
  return x;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("realize-assign-chain/thirty-writes");
  {
    Term r = thvm_realize(chain(ten4(2.0f), 30));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(term_tag(term_resolve(r)) == TAG_TEN);
    CHECK(first(r) == 32.0f);
  }

  TEST_BEGIN("realize-assign-chain/two-roots");
  {
    Term x    = chain(ten4(1.0f), 20);
    Term y    = chain(x, 10);
    Term k[2] = {x, y};
    Term r    = thvm_realize_many(term_new_ctr(0, k, 2));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(term_tag(r) == TAG_CTR);
    CHECK(first(term_ctr_at(r, 0)) == 21.0f);
    CHECK(first(term_ctr_at(r, 1)) == 31.0f);
  }

  TEST_REPORT();
}
