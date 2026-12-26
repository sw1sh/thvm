// test_blas_slices.c -- a convolution's kernels taken by BLAS a slice at a time
// (backend/cpu/blas_slices.c) give the UOp walker's values: whole numbers, so every
// sum is exact in any order.  The data gradient as one kernel,
//
//   out[b,c,x] = [0 < m[b,c,x]] * sum_p sum_s g[b, s, y % N] * w[s, c, y / N]
//
// with y the x-th place of window p in rows of N; one whose windows reach past a
// row of the weights is no matrix product and one whose buffer ends early is not
// read.  The convolution, and its weight gradient summed over the batch or with the
// batch as the output's last axis, for any padding, stride, dilation and groups.
// Matmuls of a batch of heads that lie between an operand's rows and columns.  16-bit
// floats, multiplied as floats.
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

static u32 DT = DT_FP32;          // of every buffer
static int WIDEN = 0;             // build_heads casts its loads to f32 and stores f32

static double value_at(void const *v, u32 i) {
  return DT == DT_FP32 ? ((f32 const *)v)[i]
       : DT == DT_FP64 ? ((double const *)v)[i]
       : DT == DT_FP16 ? fp16_to_f32(((u16 const *)v)[i])
       :                 bf16_to_f32(((u16 const *)v)[i]);
}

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
  return uop_buffer_inst(UOP_SCOPE_GLOBAL, DT, 1, &n, slot);
}

static u32 whole(u32 n, u32 mul) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = n;
  u32   tid = tensor_alloc(&CPU_BACKEND, s, DT), size = dtype_itemsize(DT);
  void *v   = malloc((size_t)n * size);
  for (u32 i = 0; i < n; i++) {
    i32 x = (i32)((i * mul + i / 7) % 9) - 4;
    switch (DT) {
      case DT_FP32: ((f32 *)v)[i] = (f32)x; break;
      case DT_FP64: ((double *)v)[i] = x; break;
      case DT_FP16: ((u16 *)v)[i] = f32_to_fp16((f32)x); break;
      default:      ((u16 *)v)[i] = f32_to_bf16((f32)x); break;
    }
  }
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, (u64)n * size);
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
    Term up = uop_binary(UOP_CMPLT, uop_const(DT, 0), uop_index_e(mask, to));
    all = uop_iwhere(up, all, uop_const(DT, 0));
  }
  memset(k, 0, sizeof *k);
  k->lift[0] = g;
  k->lift[1] = w;
  k->lift[2] = mask;
  for (u32 i = 0; i < 3; i++) {
    k->tids  [i] = whole(num[i] - (i == 0 ? short_by : 0), 5 + 2 * i);
    k->dtypes[i] = DT;
    k->numels[i] = num[i];
    k->bufs  [i] = TENS[k->tids[i]].buf_id;
  }
  k->ke.n_inputs               = c.masked ? 3 : 2;
  k->ke.input_tids             = k->tids;
  k->ke.input_dtypes           = k->dtypes;
  k->ke.input_numels           = k->numels;
  k->ke.output_dtype           = DT;
  k->ke.output_numel           = n_out;
  k->ke.cached_lift.in_bufs    = k->lift;
  k->ke.cached_lift.in_cap     = 3;
  k->ke.cached_lift.n_inputs   = k->ke.n_inputs;
  k->ke.cached_lift.store_root = uop_store(out, to, all);
  k->ke.cached_lift.out_buf    = out;
  k->out                       = n_out;
}

// BLAS takes the kernel, twice from one split, and gives the walker's values.
static void check_built(Built *at, char const *what) {
  Built k  = *at;
  k.ke.input_tids          = k.tids;
  k.ke.input_dtypes        = k.dtypes;
  k.ke.input_numels        = k.numels;
  k.ke.cached_lift.in_bufs = k.lift;
  u32  dt  = DT;
  DT       = k.ke.output_dtype;
  u32  got = TENS[whole(k.out, 1)].buf_id, want = TENS[whole(k.out, 1)].buf_id;
  u32  size = dtype_itemsize(DT);
  void *a = malloc((size_t)k.out * size), *b = malloc((size_t)k.out * size);
  CHECK(cpu_blas_takes(&k.ke));
  CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, got), KDISPATCH_BLAS_GEMM);
  CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, got), KDISPATCH_BLAS_GEMM);   // the split is kept
  CHECK(cpu_uop_walk(&k.ke, k.bufs, want));
  CPU_BACKEND.buf_read(got, a, (u64)k.out * size);
  CPU_BACKEND.buf_read(want, b, (u64)k.out * size);
  u32 bad = 0;
  for (u32 i = 0; i < k.out; i++) {
    double x = value_at(a, i), y = value_at(b, i);
    if (x != y && bad++ == 0) fprintf(stderr, "  %s: out[%u] BLAS %.9g, walker %.9g\n", what, i, x, y);
  }
  CHECK_EQ(bad, 0u);
  DT = dt;
  free(a);
  free(b);
  cpu_blas_slices_free(k.ke.blas_slices);
}

static void check_grad(Grad c) {
  Built k;
  char  what[64];
  build(&k, c, 0);
  snprintf(what, sizeof what, "%u images, %u taps", c.images, c.taps);
  check_built(&k, what);
}

typedef enum { FORWARD, WEIGHT, WEIGHT_BATCH_LAST } Form;

typedef struct {
  char const *name;
  Form form;
  u32  images, groups, in, out, h, w, kh, kw, stride, pad, dilation;   // in, out: channels of a group
  int  relu;
} Conv;

// Element i of a padded axis of n elements: *ok where it is one of them.
static Term padded(Term i, u32 pad, u32 n, Term *ok) {
  if (pad == 0) return i;
  Term in = uop_int_binary(UOP_IAND, uop_int_binary(UOP_ILT, icst(pad - 1), i),
                           uop_int_binary(UOP_ILT, i, icst(n + pad)));
  *ok = *ok == 0 ? in : uop_int_binary(UOP_IAND, *ok, in);
  return uop_int_binary(UOP_ISUB, i, icst(pad));
}

static void build_conv(Built *k, Conv c) {
  u32 oh = (c.h + 2 * c.pad - c.dilation * (c.kh - 1) - 1) / c.stride + 1;
  u32 ow = (c.w + 2 * c.pad - c.dilation * (c.kw - 1) - 1) / c.stride + 1;
  u32 ins = c.groups * c.in, outs = c.groups * c.out;
  int fwd = c.form == FORWARD, last = c.form == WEIGHT_BATCH_LAST;
  u32 n_y = c.images * outs * oh * ow, n_w = outs * c.in * c.kh * c.kw;
  u32 num[2] = { c.images * ins * c.h * c.w, fwd ? n_w : n_y };
  u32 n_out  = fwd ? n_y : last ? n_w * c.images : n_w;
  u32 in = fwd ? KAX_REDUCE : KAX_LOOP, at = fwd ? KAX_LOOP : KAX_REDUCE;   // of the window, the position
  Term g = uop_range(0, KAX_LOOP, c.groups), o = uop_range(1, KAX_LOOP, c.out);
  Term b = uop_range(c.form == WEIGHT ? 7 : fwd ? 2 : 6, c.form == WEIGHT ? KAX_REDUCE : KAX_LOOP, c.images);
  Term s = uop_range(fwd ? 5 : 2, in, c.in), p = uop_range(fwd ? 6 : 3, in, c.kh), q = uop_range(fwd ? 7 : 4, in, c.kw);
  Term y = uop_range(fwd ? 3 : 8, at, oh), x = uop_range(fwd ? 4 : 9, at, ow);
  Term ok  = 0;
  Term row = padded(iadd(imul(y, c.stride), imul(p, c.dilation)), c.pad, c.h, &ok);
  Term col = padded(iadd(imul(x, c.stride), imul(q, c.dilation)), c.pad, c.w, &ok);
  Term ax  = iadd(imul(iadd(imul(iadd(imul(b, ins), iadd(imul(g, c.in), s)), c.h), row), c.w), col);
  Term aw  = iadd(imul(iadd(imul(iadd(imul(iadd(imul(g, c.out), o), c.in), s), c.kh), p), c.kw), q);
  Term ay  = iadd(iadd(iadd(iadd(imul(b, outs * oh * ow), imul(g, c.out * oh * ow)), imul(o, oh * ow)), imul(y, ow)), x);
  Term X = buffer(num[0], 1), other = buffer(num[1], 2), out = buffer(n_out, 0);
  Term r[4] = { s, p, q, 0 };
  if (!fwd) {
    r[0] = last ? y : b;
    r[1] = last ? x : y;
    r[2] = x;
  }
  Term xv  = uop_index_e(X, ax);
  if (ok != 0) xv = uop_iwhere(ok, xv, uop_invalid());
  Term sum = uop_reduce_ranges(REDUCE_SUM, last ? 2 : 3, r, uop_binary(UOP_MUL, xv, uop_index_e(other, fwd ? aw : ay)));
  if (c.relu) sum = uop_iwhere(uop_binary(UOP_CMPLT, uop_const(DT, 0), sum), sum, uop_const(DT, 0));
  memset(k, 0, sizeof *k);
  k->lift[0] = X;
  k->lift[1] = other;
  for (u32 i = 0; i < 2; i++) {
    k->tids  [i] = whole(num[i], 5 + 2 * i);
    k->dtypes[i] = DT;
    k->numels[i] = num[i];
    k->bufs  [i] = TENS[k->tids[i]].buf_id;
  }
  k->ke.n_inputs               = 2;
  k->ke.output_dtype           = DT;
  k->ke.output_numel           = n_out;
  k->ke.cached_lift.in_cap     = 3;
  k->ke.cached_lift.n_inputs   = 2;
  k->ke.cached_lift.store_root = uop_store(out, fwd ? ay : last ? iadd(imul(aw, c.images), b) : aw, sum);
  k->ke.cached_lift.out_buf    = out;
  k->out                       = n_out;
}

// out[b, h, m, n] = SUM_k A[b, m, h, k] * B[b, n, h, k], or with `apart` B[b, k, h, n],
// whose rows and columns both step over the heads.
static void build_heads(Built *k, u32 batch, u32 heads, u32 M, u32 N, u32 K, int apart) {
  u32  num[2] = { batch * heads * M * K, batch * heads * N * K }, n_out = batch * heads * M * N;
  u32  to = WIDEN ? DT_FP32 : DT;
  Term A = buffer(num[0], 1), B = buffer(num[1], 2), out = uop_buffer_inst(UOP_SCOPE_GLOBAL, to, 1, &n_out, 0);
  Term b = uop_range(0, KAX_LOOP, batch), h = uop_range(1, KAX_LOOP, heads), m = uop_range(2, KAX_LOOP, M);
  Term n = uop_range(3, KAX_LOOP, N), x = uop_range(4, KAX_REDUCE, K);
  Term a = iadd(imul(iadd(imul(iadd(imul(b, M), m), heads), h), K), x);
  Term c = apart ? iadd(imul(iadd(imul(iadd(imul(b, K), x), heads), h), N), n)
                 : iadd(imul(iadd(imul(iadd(imul(b, N), n), heads), h), K), x);
  Term u = uop_index_e(A, a), v = uop_index_e(B, c);
  if (WIDEN) {
    u = uop_cast(u, DT_FP32);
    v = uop_cast(v, DT_FP32);
  }
  memset(k, 0, sizeof *k);
  k->lift[0] = A;
  k->lift[1] = B;
  for (u32 i = 0; i < 2; i++) {
    k->tids  [i] = whole(num[i], 5 + 2 * i);
    k->dtypes[i] = DT;
    k->numels[i] = num[i];
    k->bufs  [i] = TENS[k->tids[i]].buf_id;
  }
  k->ke.n_inputs               = 2;
  k->ke.output_dtype           = to;
  k->ke.output_numel           = n_out;
  k->ke.cached_lift.in_cap     = 3;
  k->ke.cached_lift.n_inputs   = 2;
  k->ke.cached_lift.store_root = uop_store(out, iadd(imul(iadd(imul(iadd(imul(b, heads), h), M), m), N), n),
                                           uop_reduce_ranges(REDUCE_SUM, 1, &x, uop_binary(UOP_MUL, u, v)));
  k->ke.cached_lift.out_buf    = out;
  k->out                       = n_out;
}

int main(void) {
  unsetenv("THVM_CPU_JIT_WARMUP");   // under it the kernels that need the JIT are declined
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

  TEST_BEGIN("blas-slices/convolution");
  static const Conv convs[] = {
    //                  images groups in out  h   w  kh kw stride pad dilation relu
    { "plain",          FORWARD, 3, 1, 4,  9, 11, 12, 3, 3, 1, 0, 1, 0 },
    { "one image",      FORWARD, 1, 1, 4,  9, 11, 12, 3, 3, 1, 0, 1, 0 },
    { "padded",         FORWARD, 3, 1, 4,  9, 11, 12, 3, 3, 1, 1, 1, 0 },
    { "padded by 2",    FORWARD, 3, 1, 2,  9, 11,  9, 5, 5, 1, 2, 1, 0 },
    { "stride",         FORWARD, 3, 1, 4,  9, 13, 14, 3, 3, 2, 1, 1, 0 },
    { "stride 3",       FORWARD, 3, 1, 4,  9, 13, 14, 2, 4, 3, 1, 1, 0 },
    { "dilation",       FORWARD, 3, 1, 4,  9, 13, 14, 3, 3, 1, 2, 2, 0 },
    { "groups",         FORWARD, 3, 3, 4,  8, 11, 12, 3, 3, 1, 1, 1, 0 },
    { "one tap",        FORWARD, 3, 1, 9,  8, 11, 12, 1, 1, 1, 0, 1, 0 },
    { "under a relu",   FORWARD, 3, 1, 4,  9, 11, 12, 3, 3, 1, 1, 1, 1 },
    { "one position",   FORWARD, 9, 1, 4,  9,  3,  3, 3, 3, 1, 0, 1, 0 },
    { "narrow image",   FORWARD, 3, 1, 4,  9, 11,  1, 3, 3, 1, 1, 1, 0 },
    { "batch of 16",    FORWARD, 16, 1, 4, 9, 11, 12, 3, 3, 1, 1, 1, 1 },
    { "large image",    FORWARD, 1, 1, 1,  8, 345, 345, 3, 3, 1, 0, 1, 1 },
  };
  for (u32 i = 0; i < sizeof convs / sizeof convs[0]; i++) {
    for (Form form = FORWARD; form <= WEIGHT_BATCH_LAST; form++) {
      Conv c = convs[i];
      char what[64];
      c.form = form;
      snprintf(what, sizeof what, "%s, %s", c.name, form == FORWARD ? "forward" : form == WEIGHT ? "weight" : "weight, batch last");
      if (form == WEIGHT_BATCH_LAST && c.images == 9) continue;   // one position leaves nothing to sum
      build_conv(&k, c);
      check_built(&k, what);
    }
  }

  TEST_BEGIN("blas-slices/the-rest-loops-over-an-image-at-once");
  build_conv(&k, (Conv){ "relu", FORWARD, 3, 1, 4, 9, 11, 12, 3, 3, 1, 1, 1, 1 });
  char *rest = cpu_blas_slices_src(&k.ke);
  int   one  = rest != NULL && strstr(rest, " < 132;") != NULL;   // 11 x 12 pixels
  CHECK(one);
  if (!one && rest != NULL) fprintf(stderr, "%s\n", strstr(rest, "void k("));
  free(rest);

  TEST_BEGIN("blas-slices/other-dtypes");
  static const u32         others[] = { DT_FP64, DT_FP16, DT_BF16 };
  static char const *const names [] = { "float64", "fp16", "bf16" };
  for (u32 j = 0; j < 3; j++) {
    DT = others[j];
    for (u32 i = 0; i < sizeof convs / sizeof convs[0]; i++) {
      Conv c = convs[i];
      char what[64];
      build_conv(&k, c);
      snprintf(what, sizeof what, "%s, %s, forward", names[j], c.name);
      check_built(&k, what);
      c.form = WEIGHT;
      build_conv(&k, c);
      snprintf(what, sizeof what, "%s, %s, weight", names[j], c.name);
      check_built(&k, what);
    }
    for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) check_grad(shapes[i]);
    check_grad((Grad){ 4, 12, 3, 1, 6, 1, 3 });
    build(&k, (Grad){ 4, 12, 3, 1, 6, 0, 3 }, 1);
    CHECK_EQ(cpu_blas_dispatch(&k.ke, k.bufs, TENS[whole(k.out, 1)].buf_id), 0);
    cpu_blas_slices_free(k.ke.blas_slices);
    for (WIDEN = 0; WIDEN < (DT == DT_FP64 ? 1 : 2); WIDEN++) {
      for (int apart = 0; apart < 2; apart++) {
        build_heads(&k, 1, 4, 12, 12, 8, apart);
        check_built(&k, WIDEN ? "heads as floats" : "heads");
        build_heads(&k, 2, 1, 40, 33, 50, apart);
        check_built(&k, WIDEN ? "matmuls as floats" : "matmuls");
      }
    }
    WIDEN = 0;
  }
  DT = DT_FP32;

  TEST_BEGIN("blas-slices/heads");
  for (int apart = 0; apart < 2; apart++) {
    build_heads(&k, 3, 4, 7, 6, 16, apart);
    check_built(&k, "heads");
    build_heads(&k, 1, 4, 12, 12, 8, apart);
    check_built(&k, "one batch of heads");
  }

  TEST_BEGIN("blas-slices/leaves-a-narrow-product-to-the-loops");
  build_heads(&k, 3, 4, 2, 2, 8, 0);
  CHECK(!cpu_blas_takes(&k.ke));
  build_conv(&k, (Conv){ "depthwise", FORWARD, 3, 8, 1, 1, 11, 12, 3, 3, 1, 1, 1, 0 });
  CHECK(!cpu_blas_takes(&k.ke));

  thvm_free();
  TEST_REPORT();
}

#else

int main(void) {
  fprintf(stderr, "test_blas_slices: no BLAS in this build, skipped\n");
  return 0;
}

#endif
