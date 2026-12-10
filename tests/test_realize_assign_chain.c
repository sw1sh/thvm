// test_realize_assign_chain.c - a chain of pending writes, each into a fresh
// buffer and reading the one before along several paths, as a chain of py
// clone()s.  wnf leaves a write stuck until its src compiles; one it met stuck
// earlier in the same realize step is not walked again (wnf_stuck), or the
// walk is exponential in the chain's length.  A read of a compiled write reads
// its src kernel's output in the same pass (materialize_write_forward), unless
// that kernel reads the write's dst or the read may lead to a write's target.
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

  TEST_BEGIN("realize-assign-chain/a-write-is-claimed-once-before-any-realize");
  {
    // Pass 0, before the first realize opens one: every cell is claimed once, past the
    // set's first growth.
    CHECK(ASSIGN_PASS_EPOCH == 0);
    int once = 1;
    for (u64 loc = 1; loc <= 10000; loc++) {
      once &= assign_fire_claim(4 * loc) == 1;
    }
    for (u64 loc = 1; loc <= 10000; loc++) {
      once &= assign_fire_claim(4 * loc) == 0;
    }
    CHECK(once);
  }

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

  TEST_BEGIN("realize-assign-chain/forwarded-writes-land");
  {
    Term d1 = ten4(0.0f), d2 = ten4(0.0f);
    Term a1 = mk_assign(d1, uop_binary(UOP_ADD, ten4(2.0f), ten4(1.0f)));
    Term a2 = mk_assign(d2, uop_binary(UOP_MUL, a1, a1));
    Term r  = thvm_realize(uop_binary(UOP_ADD, a2, a1));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 12.0f);
    CHECK(first(d1) == 3.0f);
    CHECK(first(d2) == 9.0f);
  }

  TEST_BEGIN("realize-assign-chain/self-read-write-reads-the-copy");
  {
    // The write's kernel reads its own dst: a re-fire after the write would read 3, so the
    // reads take the written buffer.
    Term x = ten4(2.0f);
    Term a = mk_assign(x, uop_binary(UOP_ADD, x, ten4(1.0f)));
    Term r = thvm_realize(uop_binary(UOP_ADD, uop_binary(UOP_MUL, a, ten4(2.0f)),
                                     uop_binary(UOP_MUL, a, ten4(3.0f))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(r) == 15.0f);
    CHECK(first(x) == 3.0f);
  }

  TEST_BEGIN("realize-assign-chain/view-write-into-a-pending-write-lands-in-its-buffer");
  {
    // py's a[0:2].assign(x) on a full: AFTER(a, ASSIGN(SHRINK(a), x)) with a itself a pending
    // write.  The SHRINK leads to the write's target, so it keeps reading a, not a's kernel output.
    Term d  = ten4(0.0f);
    Term a  = mk_assign(d, uop_binary(UOP_ADD, ten4(2.0f), ten4(1.0f)));
    u32  be[2] = {0, 2};
    Shape s2 = {0};
    s2.ndim    = 1;
    s2.dims[0] = 2;
    u32   xt = tensor_alloc(&CPU_BACKEND, s2, DT_FP32);
    float xv[2] = {7.0f, 7.0f};
    CPU_BACKEND.buf_write(TENS[xt].buf_id, xv, sizeof xv);
    Term w = uop_after(a, mk_assign(uop_shrink(a, 1, be), term_new(0, TAG_TEN, DT_FP32, xt)));
    Term r = thvm_realize(w);
    CHECK(thvm_realize_error()[0] == '\0');
    float got[4] = {0};
    CPU_BACKEND.buf_read(TENS[(u32)term_val(term_resolve(r))].buf_id, got, sizeof got);
    CHECK(got[0] == 7.0f && got[1] == 7.0f && got[2] == 3.0f && got[3] == 3.0f);
  }

  TEST_BEGIN("realize-assign-chain/updates-of-one-buffer-each-fire-once");
  {
    // py's chained x += 1 on a realized x: x_n = ASSIGN(x_{n-1}, x_{n-1} + 1), each write
    // into the buffer the one before wrote, reading it.
    for (u32 n = 1; n <= 12; n++) {
      Term x0 = ten4(0.0f), x = x0, one = ten4(1.0f);
      for (u32 i = 0; i < n; i++) {
        x = mk_assign(x, uop_binary(UOP_ADD, x, one));
      }
      (void)thvm_realize(x);
      CHECK(thvm_realize_error()[0] == '\0');
      CHECK(first(x0) == (float)n);
    }
  }

  TEST_BEGIN("realize-assign-chain/a-chain-of-updates-is-one-kernel-each");
  {
    // tinygrad runs each update's kernel once, storing into the buffer: no
    // copy, and no re-run of an update that already landed.
    Term x0 = ten4(0.0f), x = x0, one = ten4(1.0f);
    for (u32 i = 0; i < 8; i++) {
      x = mk_assign(x, uop_binary(UOP_ADD, x, one));
    }
    u64 k0 = GC_COUNTS[0];
    (void)thvm_realize(x);
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(x0) == 8.0f);
    CHECK(GC_COUNTS[0] - k0 == 8);
  }

  TEST_BEGIN("realize-assign-chain/a-write-reading-none-of-a-pending-one-lands-after-it");
  {
    // The second write stores into the buffer only once the first one has.
    Term x0 = ten4(0.0f);
    Term x1 = mk_assign(x0, uop_binary(UOP_ADD, x0, ten4(1.0f)));
    Term x2 = mk_assign(x1, uop_binary(UOP_MUL, ten4(3.0f), ten4(2.0f)));
    (void)thvm_realize(x2);
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(x0) == 6.0f);
  }

  TEST_BEGIN("realize-assign-chain/reads-between-updates-keep-their-values");
  {
    // tinygrad's test_pending_assign_chain_preserves_intermediate_reads, one
    // realize per read as its item() calls, then all reads in one realize.
    for (u32 together = 0; together < 2; together++) {
      Term x0 = ten4(0.0f), one = ten4(1.0f), zero = ten4(0.0f), x = x0, k[4];
      for (u32 i = 0; i < 3; i++) {
        k[i] = uop_binary(UOP_ADD, x, zero);
        x    = mk_assign(x, uop_binary(UOP_ADD, x, one));
      }
      k[3] = x;
      if (together) {
        Term r = thvm_realize_many(term_new_ctr(0, k, 4));
        CHECK(thvm_realize_error()[0] == '\0');
        for (u32 i = 0; i < 4; i++) {
          k[i] = term_ctr_at(r, i);
        }
      } else {
        for (u32 i = 0; i < 4; i++) {
          k[i] = thvm_realize(k[i]);
          CHECK(thvm_realize_error()[0] == '\0');
        }
      }
      for (u32 i = 0; i < 3; i++) {
        CHECK(first(k[i]) == (float)i);
      }
      CHECK(first(x0) == 3.0f);
    }
  }

  TEST_BEGIN("realize-assign-chain/two-update-chains-realize-together");
  {
    Term a0 = ten4(0.0f), b0 = ten4(0.0f), a = a0, b = b0, one = ten4(1.0f);
    for (u32 i = 0; i < 6; i++) {
      a = mk_assign(a, uop_binary(UOP_ADD, a, one));
      b = mk_assign(b, uop_binary(UOP_ADD, b, one));
    }
    Term k[2] = {a, b};
    (void)thvm_realize_many(term_new_ctr(0, k, 2));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(first(a0) == 6.0f);
    CHECK(first(b0) == 6.0f);
  }

  TEST_BEGIN("realize-assign-chain/slice-updates-of-one-buffer-are-linear");
  {
    // py's chained x[0:1] += 1: AFTER(x, ASSIGN(x[0:1], x[0:1] + 1)), each step reading the
    // one before twice: walked once per realize step, not 2^n times, and every step lands
    // once however many realize steps the chain takes (tinygrad's test_assign_slice_add
    // goes to 100).
    Term x0 = ten4(0.0f), x = x0;
    u32  be[2] = {0, 1};
    Term one = uop_shrink(ten4(1.0f), 1, be);
    for (u32 i = 0; i < 100; i++) {
      Term v = uop_shrink(x, 1, be);
      x = uop_after(x, mk_assign(v, uop_binary(UOP_ADD, v, one)));
    }
    (void)thvm_realize(x);
    CHECK(thvm_realize_error()[0] == '\0');
    float got[4] = {0};
    CPU_BACKEND.buf_read(TENS[(u32)term_val(x0)].buf_id, got, sizeof got);
    CHECK(got[0] == 100.0f && got[1] == 0.0f && got[2] == 0.0f && got[3] == 0.0f);
  }

  TEST_BEGIN("realize-assign-chain/slice-updates-compile-in-one-pass");
  {
    // Each step reads the buffer its predecessor's kernel stores into (after_forward) and
    // stores through its view of it (store_target_view_dst), so the chain compiles in one
    // realize pass, as tinygrad schedules it in one: materialize's work grows linearly in
    // the chain's length, one kernel per step.
    u64 calls[2];
    for (u32 r = 0; r < 2; r++) {
      u32  n     = 100 * (r + 1);
      Term x0    = ten4(0.0f), x = x0;
      u32  be[2] = {0, 1};
      Term one   = uop_shrink(ten4(1.0f), 1, be);
      for (u32 i = 0; i < n; i++) {
        Term v = uop_shrink(x, 1, be);
        x = uop_after(x, mk_assign(v, uop_binary(UOP_ADD, v, one)));
      }
      u64 c0 = HOT_MATERIALIZE_CALLS, k0 = GC_COUNTS[0];
      (void)thvm_realize(x);
      calls[r] = HOT_MATERIALIZE_CALLS - c0;
      CHECK(thvm_realize_error()[0] == '\0');
      CHECK(first(x0) == (float)n);
      CHECK(GC_COUNTS[0] - k0 == n);
    }
    CHECK(calls[1] < 3 * calls[0]);
  }

  TEST_BEGIN("realize-assign-chain/a-slice-write-reading-none-of-a-pending-one-lands-after-it");
  {
    // x[0:1] = 5, x[1:2] += 1, x[0:1] = 3 + 4: the last write reads none of the ones
    // before, so it stores into x[0:1] only once the first one has.
    Term x0    = ten4(0.0f), x = x0;
    u32  b0[2] = {0, 1}, b1[2] = {1, 2};
    Term v     = uop_shrink(x, 1, b0);
    x = uop_after(x, mk_assign(v, uop_shrink(ten4(5.0f), 1, b0)));
    Term w = uop_shrink(x, 1, b1);
    x = uop_after(x, mk_assign(w, uop_binary(UOP_ADD, w, uop_shrink(ten4(1.0f), 1, b1))));
    v = uop_shrink(x, 1, b0);
    Term seven = uop_binary(UOP_ADD, uop_shrink(ten4(3.0f), 1, b0), uop_shrink(ten4(4.0f), 1, b0));
    x = uop_after(x, mk_assign(v, seven));
    (void)thvm_realize(x);
    CHECK(thvm_realize_error()[0] == '\0');
    float got[4] = {0};
    CPU_BACKEND.buf_read(TENS[(u32)term_val(x0)].buf_id, got, sizeof got);
    CHECK(got[0] == 7.0f && got[1] == 1.0f && got[2] == 0.0f && got[3] == 0.0f);
  }

  TEST_REPORT();
}
