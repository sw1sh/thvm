// test_assign_store_target.c - tinygrad stores an assign's value into its
// target (schedule/prepare.py:243-244): the kernel ASSIGN(dst, src)'s src
// compiles to writes dst's buffer, and interact_assign copies nothing
// (materialize_store_target).  A dst that is a slice of its buffer takes the
// store through its view.  A src reading dst anywhere but at the address it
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

// Whether it stores into tid's buffer through a view of it (an alias TEN).
static int last_kernel_stores_into(u32 tid) {
  KernelEntry const *ke = &KERNELS[KERNELS_NEXT - 1];
  return ke->stores_target && ke->output_tid != tid && TENS[ke->output_tid].buf_id == TENS[tid].buf_id;
}

// Whether a kernel emitted at or after k0 stores into tid.
static int a_kernel_since_stores(u32 k0, u32 tid) {
  for (u32 k = k0; k < KERNELS_NEXT; k++) {
    if (KERNELS[k].stores_target && KERNELS[k].output_tid == tid) {
      return 1;
    }
  }
  return 0;
}

static Term arange(u32 ndim, u32 const *dims) {
  float v[64];
  u32   n = 1;
  for (u32 d = 0; d < ndim; d++) {
    n *= dims[d];
  }
  for (u32 i = 0; i < n; i++) {
    v[i] = (float)i;
  }
  return ten(ndim, dims, v);
}

static int buf_is(u32 tid, float const *want, u32 n) {
  float got[64];
  CPU_BACKEND.buf_read(TENS[tid].buf_id, got, n * sizeof(float));
  for (u32 i = 0; i < n; i++) {
    if (got[i] != want[i]) {
      return 0;
    }
  }
  return 1;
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

  TEST_BEGIN("assign-store-target/a-slice-write-stores-through-its-view");
  {
    // x[2:6].assign(a + b): the kernel stores into x at x[2:6]'s offset.
    u32   dims[1] = {8};
    Term  x       = arange(1, dims);
    u32   xt      = (u32)term_val(x);
    u32   se[2]   = {2, 6};
    u64   k0      = GC_COUNTS[0];
    Term  v       = uop_binary(UOP_ADD, ten4(1, 2, 3, 4), ten4(10, 10, 10, 10));
    (void)thvm_realize(mk_assign(uop_shrink(x, 1, se), v));
    CHECK(thvm_realize_error()[0] == '\0');
    float want[8] = {0, 1, 11, 12, 13, 14, 6, 7};
    CHECK(buf_is(xt, want, 8));
    CHECK(last_kernel_stores_into(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_BEGIN("assign-store-target/a-slice-update-stays-in-place");
  {
    // xs = x[2:6]; xs.assign(xs + 1) (tinygrad's test_assign_slice): xs reads x
    // where it stores.
    u32  dims[1] = {8};
    Term x       = arange(1, dims);
    u32  xt      = (u32)term_val(x);
    u32  se[2]   = {2, 6};
    Term xs      = uop_shrink(x, 1, se);
    u64  k0      = GC_COUNTS[0];
    (void)thvm_realize(mk_assign(xs, uop_binary(UOP_ADD, xs, ten4(1, 1, 1, 1))));
    CHECK(thvm_realize_error()[0] == '\0');
    float want[8] = {0, 1, 3, 4, 5, 6, 6, 7};
    CHECK(buf_is(xt, want, 8));
    CHECK(last_kernel_stores_into(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_BEGIN("assign-store-target/a-2d-slice-update-stays-in-place");
  {
    // x[1:3, 1:3] += 1 over a 4x4 x: a view with row stride 4 and offset 5.
    u32  dims[2] = {4, 4};
    Term x       = arange(2, dims);
    u32  xt      = (u32)term_val(x);
    u32  se[4]   = {1, 3, 1, 3};
    u32  od[2]   = {2, 2};
    float ones[4] = {1, 1, 1, 1};
    Term xs      = uop_shrink(x, 2, se);
    (void)thvm_realize(mk_assign(xs, uop_binary(UOP_ADD, xs, ten(2, od, ones))));
    CHECK(thvm_realize_error()[0] == '\0');
    float want[16];
    for (int i = 0; i < 16; i++) {
      int r = i / 4, c = i % 4;
      want[i] = (float)i + ((r >= 1 && r < 3 && c >= 1 && c < 3) ? 1.0f : 0.0f);
    }
    CHECK(buf_is(xt, want, 16));
    CHECK(last_kernel_stores_into(xt));
  }

  TEST_BEGIN("assign-store-target/a-shifted-slice-read-keeps-the-copy");
  {
    // x[1:5].assign(x[2:6] + 1) (tinygrad's test_assign_slice_alt): element j
    // reads x[j + 1], which the store writes at element j + 1 later, but the
    // read is not at the store's own address.
    u32  dims[1] = {8};
    Term x       = arange(1, dims);
    u32  xt      = (u32)term_val(x);
    u32  dst[2]  = {1, 5}, src[2] = {2, 6};
    (void)thvm_realize(mk_assign(uop_shrink(x, 1, dst),
                                 uop_binary(UOP_ADD, uop_shrink(x, 1, src), ten4(1, 1, 1, 1))));
    CHECK(thvm_realize_error()[0] == '\0');
    float want[8] = {0, 3, 4, 5, 6, 5, 6, 7};
    CHECK(buf_is(xt, want, 8));
    CHECK(!last_kernel_stores_into(xt));
  }

  TEST_BEGIN("assign-store-target/a-flipped-target-keeps-the-copy");
  {
    // A negative stride: no store composes through it.
    Term x  = ten4(0, 0, 0, 0);
    u32  xt = (u32)term_val(x);
    (void)thvm_realize(mk_assign(uop_flip(x, 1u), uop_binary(UOP_ADD, ten4(1, 2, 3, 4), ten4(1, 1, 1, 1))));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(x, 5, 4, 3, 2));
    CHECK(!last_kernel_stores_into(xt));
  }

  TEST_BEGIN("assign-store-target/a-pending-slice-write-stores-through-its-view");
  {
    // AFTER(x, ASSIGN(x[0:4], v)), py's lazy view assign realized.
    u32  dims[1] = {8};
    Term x       = arange(1, dims);
    u32  xt      = (u32)term_val(x);
    u32  se[2]   = {0, 4};
    u64  k0      = GC_COUNTS[0];
    Term v       = uop_binary(UOP_MUL, ten4(1, 2, 3, 4), ten4(7, 7, 7, 7));
    (void)thvm_realize(uop_after(x, mk_assign(uop_shrink(x, 1, se), v)));
    CHECK(thvm_realize_error()[0] == '\0');
    float want[8] = {7, 14, 21, 28, 4, 5, 6, 7};
    CHECK(buf_is(xt, want, 8));
    CHECK(last_kernel_stores_into(xt));
    CHECK(GC_COUNTS[0] - k0 == 1);
  }

  TEST_BEGIN("assign-store-target/a-read-of-a-write-reads-its-target");
  {
    // (d.assign(a + b)) * 2: the write's kernel stores into d, and the read
    // reads d once it ran.
    Term d  = ten4(0, 0, 0, 0);
    u32  dt = (u32)term_val(d);
    u32  k0 = KERNELS_NEXT;
    Term a  = mk_assign(d, uop_binary(UOP_ADD, ten4(1, 2, 3, 4), ten4(1, 1, 1, 1)));
    Term r  = thvm_realize(uop_binary(UOP_MUL, a, ten4(2, 2, 2, 2)));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(r, 4, 6, 8, 10));
    CHECK(eq4(d, 2, 3, 4, 5));
    CHECK(a_kernel_since_stores(k0, dt));
  }

  TEST_BEGIN("assign-store-target/a-write-read-by-another-root-is-two-kernels");
  {
    // b.assign(b * 0.9 + g); p.assign(p - b * 0.5); p.realize(b)
    // (py/tests/test_fill_producer.py): each kernel stores into its target.
    Term b  = ten4(0, 0, 0, 0);
    Term g  = ten4(1, 2, 3, 4);
    Term p  = ten4(10, 10, 10, 10);
    u32  bt = (u32)term_val(b), pt = (u32)term_val(p);
    Term ab = mk_assign(b, uop_binary(UOP_ADD, uop_binary(UOP_MUL, b, ten4(0.9f, 0.9f, 0.9f, 0.9f)), g));
    Term ap = mk_assign(p, uop_binary(UOP_ADD, p, uop_binary(UOP_MUL, ab, ten4(-0.5f, -0.5f, -0.5f, -0.5f))));
    u32  k0   = KERNELS_NEXT;
    u64  d0   = GC_COUNTS[0];
    Term k[2] = {ap, ab};
    (void)thvm_realize_many(term_new_ctr(0, k, 2));
    CHECK(thvm_realize_error()[0] == '\0');
    CHECK(eq4(b, 1, 2, 3, 4));
    CHECK(eq4(p, 9.5f, 9, 8.5f, 8));
    CHECK(a_kernel_since_stores(k0, bt));
    CHECK(a_kernel_since_stores(k0, pt));
    CHECK(GC_COUNTS[0] - d0 == 2);
  }

  TEST_REPORT();
}
