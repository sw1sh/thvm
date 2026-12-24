// test_blas_slices.c -- a convolution's data gradient as one kernel,
//
//   out[b,c,x] = [0 < m[b,c,x]] * sum_p sum_s g[b, s, y % N] * w[s, c, y / N]
//
// y the x-th place of window p in rows of N, is taken by BLAS an image at a time
// (backend/cpu/blas_slices.c) and gives the UOp walker's values: whole numbers,
// so every sum is exact in any order.  A kernel whose windows reach past a row of
// the weights is no matrix product and one whose buffer ends early is not read.
#include "../src/thvm.c"
#include "test.h"

#if HAVE_BLAS

#define OUT_CH 3u

typedef struct {
  u32 images, n, taps, pad, chans;
  int masked;
  u32 reach;                      // taps the windows run over: `taps`, or more
} Grad;

typedef struct {
  KernelEntry ke;
  Term        lift [3];
  u32         tids [3], dtypes[3], numels[3], bufs[3];
  u32         out;
} Built;

static Term icst(u32 v) {
  return uop_const(DT_INT32, v);
}
static Term iadd(Term a, Term b) {
  return uop_int_binary(UOP_IADD, a, b);
}
static Term imul(Term a, u32 k) {
  return uop_int_binary(UOP_IMUL, a, icst(k));
}
static Term buffer(u32 n, u32 slot) {
  return uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &n, slot);
}

static u32 whole(u32 n, u32 mul) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = n;
  u32  tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  f32 *v   = malloc(n * sizeof *v);
  for (u32 i = 0; i < n; i++) v[i] = (f32)((i32)((i * mul + i / 7) % 9) - 4);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, (u64)n * sizeof *v);
  free(v);
  return tid;
}

// `short_by`: elements the buffer of g lacks at its end.
static void build(Built *k, Grad c, u32 short_by) {
  u32  m   = c.n + 2 * c.pad, big = m + 1, n_out = c.images * OUT_CH * c.n;
  u32  num[3] = { c.images * c.chans * c.n, c.chans * OUT_CH * c.taps, n_out };
  Term g   = buffer(num[0], 1), w = buffer(num[1], 2), mask = buffer(num[2], 3), out = buffer(n_out, 0);
  Term b   = uop_range(0, KAX_LOOP, c.images), ch = uop_range(1, KAX_LOOP, OUT_CH), x = uop_range(2, KAX_LOOP, c.n);
  Term win = uop_range(3, KAX_REDUCE, c.reach + 1), s = uop_range(4, KAX_REDUCE, c.chans);
  Term at  = iadd(x, imul(win, m));
  Term in  = uop_int_binary(UOP_ILT, at, icst(c.reach * big - c.pad));
  Term y   = uop_iwhere(in, iadd(at, icst(c.pad)), uop_invalid());
  Term tap = uop_int_binary(UOP_IDIV, y, icst(big)), pos = uop_int_binary(UOP_IMOD, y, icst(big));
  Term ok  = uop_int_binary(UOP_IAND, in, uop_int_binary(UOP_ILT, pos, icst(c.n)));
  Term gv  = uop_index_e(g, iadd(iadd(imul(b, c.chans * c.n), imul(s, c.n)), uop_iwhere(ok, pos, uop_invalid())));
  Term wv  = uop_index_e(w, iadd(imul(iadd(imul(s, OUT_CH), ch), c.taps), tap));
  Term sum = uop_reduce_ranges(REDUCE_SUM, 1, &s, uop_binary(UOP_MUL, wv, gv));
  Term all = uop_reduce_ranges(REDUCE_SUM, 1, &win, uop_iwhere(ok, sum, uop_invalid()));
  Term to  = iadd(iadd(imul(b, OUT_CH * c.n), imul(ch, c.n)), x);
  if (c.masked) {
    Term up = uop_binary(UOP_CMPLT, uop_const(DT_FP32, 0), uop_index_e(mask, to));
    all = uop_iwhere(up, all, uop_const(DT_FP32, 0));
  }
  memset(k, 0, sizeof *k);
  k->lift[0] = g;
  k->lift[1] = w;
  k->lift[2] = mask;
  for (u32 i = 0; i < 3; i++) {
    k->tids  [i] = whole(num[i] - (i == 0 ? short_by : 0), 5 + 2 * i);
    k->dtypes[i] = DT_FP32;
    k->numels[i] = num[i];
    k->bufs  [i] = TENS[k->tids[i]].buf_id;
  }
  k->ke.n_inputs               = c.masked ? 3 : 2;
  k->ke.input_tids             = k->tids;
  k->ke.input_dtypes           = k->dtypes;
  k->ke.input_numels           = k->numels;
  k->ke.output_dtype           = DT_FP32;
  k->ke.output_numel           = n_out;
  k->ke.cached_lift.in_bufs    = k->lift;
  k->ke.cached_lift.in_cap     = 3;
  k->ke.cached_lift.n_inputs   = k->ke.n_inputs;
  k->ke.cached_lift.store_root = uop_store(out, to, all);
  k->ke.cached_lift.out_buf    = out;
  k->out                       = n_out;
}

static void check_grad(Grad c) {
  Built k;
  build(&k, c, 0);
  u32  got = TENS[whole(k.out, 1)].buf_id, want = TENS[whole(k.out, 1)].buf_id;
  f32 *a = malloc(k.out * sizeof *a), *b = malloc(k.out * sizeof *b);
  CHECK(cpu_blas_takes(&k.ke));
  CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, got), KDISPATCH_BLAS_GEMM);
  CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, got), KDISPATCH_BLAS_GEMM);   // the split is kept
  CHECK(cpu_uop_walk(&k.ke, k.bufs, want));
  CPU_BACKEND.buf_read(got, a, (u64)k.out * sizeof *a);
  CPU_BACKEND.buf_read(want, b, (u64)k.out * sizeof *b);
  u32 bad = 0;
  for (u32 i = 0; i < k.out; i++) {
    if (a[i] != b[i] && bad++ == 0) {
      fprintf(stderr, "  %u images, %u taps: out[%u] BLAS %.9g, walker %.9g\n", c.images, c.taps, i, a[i], b[i]);
    }
  }
  CHECK_EQ(bad, 0u);
  free(a);
  free(b);
  cpu_blas_slices_free(k.ke.blas_slices);
}

int main(void) {
  thvm_init();

  TEST_BEGIN("blas-slices/data-gradient");
  static const Grad shapes[] = {
    { 4, 12, 3, 1, 6, 0, 3 }, { 5, 17, 5, 2, 8, 0, 5 }, { 1, 12, 3, 1, 6, 0, 3 }, { 7, 9, 2, 0, 33, 0, 2 },
  };
  for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) check_grad(shapes[i]);

  TEST_BEGIN("blas-slices/under-a-relu");
  check_grad((Grad){ 4, 12, 3, 1, 6, 1, 3 });

  Built k;
  TEST_BEGIN("blas-slices/declines-a-window-past-the-weights");
  build(&k, (Grad){ 4, 12, 3, 1, 6, 0, 4 }, 0);
  CHECK(!cpu_blas_takes(&k.ke));

  TEST_BEGIN("blas-slices/declines-a-short-buffer");
  build(&k, (Grad){ 4, 12, 3, 1, 6, 0, 3 }, 1);
  CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, TENS[whole(k.out, 1)].buf_id), 0);
  cpu_blas_slices_free(k.ke.blas_slices);

  thvm_free();
  TEST_REPORT();
}

#else

int main(void) {
  fprintf(stderr, "test_blas_slices: no BLAS in this build, skipped\n");
  return 0;
}

#endif
