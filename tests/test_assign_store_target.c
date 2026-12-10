// test_assign_store_target.c - tinygrad stores an assign's value into its
// target (schedule/prepare.py:243-244): the kernel ASSIGN(dst, src)'s src
// compiles to writes dst's buffer, and interact_assign copies nothing
// (materialize_store_target).  A src reading dst anywhere but at the address it
// stores, or under a REDUCE, or read by another root, keeps its own output and
// the copy.
#include "../src/thvm.c"
#include "test.h"

static Term mk_assign(Term dst, Term src) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, dst);
  heap_set(loc + 1, src);
  return term_new(0, TAG_UOP, UOP_ASSIGN, loc);
}

static Term ten(u32 ndim, u32 const *dims, float const *v) {
  Shape s = {0};
  s.ndim  = ndim;
  u32 n   = 1;
  for (u32 d = 0; d < ndim; d++) {
    s.dims[d] = dims[d];
    n *= dims[d];
  }
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, n * sizeof(float));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static Term ten4(float a, float b, float c, float d) {
  u32   dims[1] = {4};
  float v[4]    = {a, b, c, d};
  return ten(1, dims, v);
}

static void read4(Term t, float *out) {
  CPU_BACKEND.buf_read(TENS[(u32)term_val(term_resolve(t))].buf_id, out, 4 * sizeof(float));
}

static int eq4(Term t, float a, float b, float c, float d) {
  float v[4];
  read4(t, v);
  return v[0] == a && v[1] == b && v[2] == c && v[3] == d;
}

// The kernel the last realize emitted, and whether it stores into tid.
static int last_kernel_stores(u32 tid) {
  KernelEntry const *ke = &KERNELS[KERNELS_NEXT - 1];
  return ke->stores_target && ke->output_tid == tid;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("assign-store-target/in-place-update-writes-the-target");
  {
    Term x  = ten4(1, 2, 3, 4);
    u32  xt = (u32)term_val(x);
    u64  k0 = GC_COUNTS[0];
    Term r  = thvm_realize(mk_assign(x, uop_binary(UOP_ADD, x, ten4(1, 1, 1, 1))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK((u32)term_val(term_resolve(r)) == xt);
    CHECK(eq4(x, 2, 3, 4, 5));
    CHECK(last_kernel_stores(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_BEGIN("assign-store-target/each-realize-applies-once");
  {
    Term x = ten4(0, 0, 0, 0);
    Term g = ten4(1, 2, 3, 4);
    for (int i = 0; i < 3; i++) {
      // x = x * 0.5 + g, an optimizer step's shape.
      Term s = uop_binary(UOP_ADD, uop_binary(UOP_MUL, x, ten4(0.5f, 0.5f, 0.5f, 0.5f)), g);
      (void)thvm_realize(mk_assign(x, s));
      CHECK(thvm_realize_error()[0] == '\0');
    }
    CHECK(eq4(x, 1.75f, 3.5f, 5.25f, 7.0f));
  }

  TEST_BEGIN("assign-store-target/a-spent-assign-reads-its-target");
  {
    // The realize strips the kernel once nothing reaches it, as it would the copy's
    // output: realizing the assign again reads x and steps it no further.
    Term x = ten4(1, 1, 1, 1);
    Term a = mk_assign(x, uop_binary(UOP_ADD, x, ten4(1, 1, 1, 1)));
    (void)thvm_realize(a);
    (void)thvm_realize(a);
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, 2, 2, 2, 2));
  }

  TEST_BEGIN("assign-store-target/a-permuted-read-keeps-the-copy");
  {
    u32   dims[2] = {2, 2};
    float v[4]    = {1, 2, 3, 4};
    Term  x       = ten(2, dims, v);
    u32   perm[2] = {1, 0};
    Term  r = thvm_realize(mk_assign(x, uop_binary(UOP_ADD, uop_permute(x, 2, perm), ten(2, dims, (float[4]){0, 0, 0, 0}))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(term_tag(term_resolve(r)) == TAG_TEN);
    CHECK(!last_kernel_stores((u32)term_val(x)));
    CHECK(eq4(x, 1, 3, 2, 4));
  }

  TEST_BEGIN("assign-store-target/a-reduce-over-the-target-keeps-the-copy");
  {
    // x - sum(x): every element reads all of x, which the store overwrites.
    Term x  = ten4(1, 2, 3, 4);
    u32  one[1] = {1}, four[1] = {4};
    Term s  = uop_expand(uop_reshape(uop_reduce(REDUCE_SUM, 0, x), 1, one), 1, four);
    (void)thvm_realize(mk_assign(x, uop_binary(UOP_ADD, x, uop_unary(UOP_NEG, s))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, -9, -8, -7, -6));
  }

  TEST_BEGIN("assign-store-target/a-sibling-root-reads-the-value");
  {
    // {x.assign(s), s * 2} with s = x + 1: the second root reads s, not x after the write.
    Term x    = ten4(1, 1, 1, 1);
    Term s    = uop_binary(UOP_ADD, x, ten4(1, 1, 1, 1));
    Term k[2] = {mk_assign(x, s), uop_binary(UOP_MUL, s, ten4(2, 2, 2, 2))};
    Term r    = thvm_realize_many(term_new_ctr(0, k, 2));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, 2, 2, 2, 2));
    CHECK(eq4(term_ctr_at(r, 1), 4, 4, 4, 4));
  }

  TEST_BEGIN("assign-store-target/a-reader-of-the-assign-reads-the-write");
  {
    // (x.assign(x + 1)) * 3 + x.assign(x + 1): one write, read twice.
    Term x = ten4(1, 2, 3, 4);
    Term a = mk_assign(x, uop_binary(UOP_ADD, x, ten4(1, 1, 1, 1)));
    Term r = thvm_realize(uop_binary(UOP_ADD, uop_binary(UOP_MUL, a, ten4(3, 3, 3, 3)), a));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, 2, 3, 4, 5));
    CHECK(eq4(r, 8, 12, 16, 20));
  }

  TEST_BEGIN("assign-store-target/a-padded-read-at-the-store-stays-in-place");
  {
    // x + pad(x[:, 0:2]) (tinygrad's test_permuted_assignment_masked_view_possible):
    // the pad gates x's address, which is the store's wherever it reads.
    u32   dims[2] = {4, 4};
    float v[16];
    for (int i = 0; i < 16; i++) {
      v[i] = (float)i;
    }
    Term x     = ten(2, dims, v);
    u32  xt    = (u32)term_val(x);
    u32  sh[4] = {0, 4, 0, 2}, pd[4] = {0, 0, 0, 2};
    u64  k0    = GC_COUNTS[0];
    (void)thvm_realize(mk_assign(x, uop_binary(UOP_ADD, x, uop_pad(uop_shrink(x, 2, sh), 2, pd))));
    CHECK(thvm_realize_error()[0] == '\0');
    float out[16];
    CPU_BACKEND.buf_read(TENS[xt].buf_id, out, sizeof out);
    int ok = 1;
    for (int i = 0; i < 16; i++) {
      ok &= out[i] == ((i % 4) < 2 ? 2.0f * (float)i : (float)i);
    }
    CHECK(ok);
    CHECK(last_kernel_stores(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_BEGIN("assign-store-target/a-shifted-padded-read-keeps-the-copy");
  {
    // x + pad(x[:, 0:3], one column before): element j reads x[j - 1], which the
    // store overwrites first.
    u32   dims[2] = {4, 4};
    float v[16];
    for (int i = 0; i < 16; i++) {
      v[i] = (float)i;
    }
    Term x     = ten(2, dims, v);
    u32  xt    = (u32)term_val(x);
    u32  sh[4] = {0, 4, 0, 3}, pd[4] = {0, 0, 1, 0};
    (void)thvm_realize(mk_assign(x, uop_binary(UOP_ADD, x, uop_pad(uop_shrink(x, 2, sh), 2, pd))));
    CHECK(thvm_realize_error()[0] == '\0');
    float out[16];
    CPU_BACKEND.buf_read(TENS[xt].buf_id, out, sizeof out);
    int ok = 1;
    for (int i = 0; i < 16; i++) {
      ok &= out[i] == ((i % 4) >= 1 ? 2.0f * (float)i - 1.0f : (float)i);
    }
    CHECK(ok);
    CHECK(!last_kernel_stores(xt));
  }

  TEST_BEGIN("assign-store-target/a-repeated-write-is-one");
  {
    // x.assign(v); x.assign(v): one kernel, storing into x.
    Term x  = ten4(0, 0, 0, 0);
    u32  xt = (u32)term_val(x);
    Term v  = uop_binary(UOP_ADD, ten4(1, 2, 3, 4), ten4(1, 1, 1, 1));
    u64  k0 = GC_COUNTS[0];
    (void)thvm_realize(mk_assign(mk_assign(x, v), v));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, 2, 3, 4, 5));
    CHECK(last_kernel_stores(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_REPORT();
}
