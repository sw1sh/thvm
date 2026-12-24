// test_row_store.c -- a C kernel that runs its output's contiguous axis innermost
// (rmu_emit_store_row in render_uop.c) gives the CPU UOp walker's bits.
//
//   conv   out[c,x] = b[c] + sum_s sum_k in[s, x + k - P] * w[c,s,k], P zeros of
//          padding on each side, which split the row where they begin
//   fold   out[x] = sum_i in[i,x], and the same max
//   grad   out[c,x] = sum_p sum_s g[s, y % N] * w[s, c, y / N], y the x-th place
//          of window p in rows of N: a convolution's data gradient as tinygrad's
//          movement ops give it, 0 where y or y % N is outside
//   pad    out[b,r,x] = 3 * in[b, S * r - P, x - P], 0 where that is outside, and
//          with x - P counted from the end: no sum, but the guarded load that
//          clang 18 vectorizes wrongly
//   bias   out[b,c,x] = in[b,c,x] + bias[c]: no sum, but x still runs innermost
// Each kernel is rendered, compiled as the CPU JIT compiles it, run, and compared
// with the walker bit for bit; a NaN matches a NaN.
#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"
#include <dlfcn.h>

#define OUT_CH 2u
#define IN_CH  3u

typedef struct {
  Term        root;
  Term        out;
  Term        in[3];
  u32         n_in;
  u32         n_out;
  unsigned    numels[3];
  f32 const  *data[3];
} RowKernel;

static Term icst(i32 v) {
  return uop_const(DT_INT32, (u32)v);
}
static Term iadd(Term a, Term b) {
  return uop_int_binary(UOP_IADD, a, b);
}
static Term imul(Term a, u32 k) {
  return uop_int_binary(UOP_IMUL, a, icst((i32)k));
}
static Term buffer(u32 n, u32 slot) {
  return uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_FP32, 1, &n, slot);
}

static char SRC[1 << 16];
static void render(RowKernel const *k) {
  FILE *fp = fmemopen(SRC, sizeof SRC, "w");
  cg_render_uop_kernel_c(k->root, "k_row", k->out, k->in, k->n_in, fp);
  fclose(fp);
}

static int run_compiled(RowKernel const *k, f32 *res) {
  char path[] = "/tmp/thvm_row_store_XXXXXX.c", so[64];
  int  fd = mkstemps(path, 2);
  if (fd < 0) {
    return 0;
  }
  FILE *cf = fdopen(fd, "w");
  fputs(SRC, cf);
  fclose(cf);
  snprintf(so, sizeof so, "%s.so", path);
  void *h = cpu_jit_compile_shared(path, so, 1) ? dlopen(so, RTLD_NOW) : NULL;
  typedef void (*kfn)(void *, const void *const *, unsigned, const unsigned *, const unsigned *);
  kfn kf = (h != NULL) ? (kfn)dlsym(h, "k_row") : NULL;
  if (kf != NULL) {
    kf(res, (void const *const *)k->data, k->n_out, k->numels, NULL);
  } else {
    fprintf(stderr, "  compile failed:\n%s\n", SRC);
  }
  if (h != NULL) {
    dlclose(h);
  }
  unlink(path);
  unlink(so);
  return kf != NULL;
}

static u32 mk_f32(u32 n, f32 const *data) {
  Shape s = {0};
  s.ndim = 1;
  s.dims[0] = n;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  if (data != NULL) {
    CPU_BACKEND.buf_write(TENS[tid].buf_id, (void *)data, (u64)n * sizeof(f32));
  }
  return tid;
}

static int run_walker(RowKernel const *k, f32 *res) {
  KernelEntry ke;
  memset(&ke, 0, sizeof ke);
  u32  tids[3] = {0}, buf_ids[3];
  Term lift[3] = {0};
  for (u32 s = 0; s < k->n_in; s++) {
    buf_ids[s] = TENS[mk_f32(k->numels[s], k->data[s])].buf_id;
    lift[s]    = k->in[s];
  }
  u32 tout = mk_f32(k->n_out, NULL);
  ke.n_inputs               = k->n_in;
  ke.input_tids             = tids;
  ke.output_dtype           = DT_FP32;
  ke.cached_lift.in_bufs    = lift;
  ke.cached_lift.in_cap     = 3;
  ke.cached_lift.n_inputs   = k->n_in;
  ke.cached_lift.store_root = k->root;
  ke.cached_lift.out_buf    = k->out;
  if (!cpu_uop_walk(&ke, buf_ids, TENS[tout].buf_id)) {
    return 0;
  }
  CPU_BACKEND.buf_read(TENS[tout].buf_id, res, k->n_out * sizeof(f32));
  return 1;
}

// `row`: the kernel holds a row of sums.
static void check_kernel(RowKernel const *k, int row, char const *what) {
  static f32 got[4096], want[4096];
  render(k);
  CHECK_EQ(strstr(SRC, "_acc2[") != NULL, row);
  CHECK(run_compiled(k, got));
  CHECK(run_walker(k, want));
  u32 bad = 0;
  for (u32 i = 0; i < k->n_out; i++) {
    if (memcmp(&got[i], &want[i], sizeof(f32)) != 0 && !(isnan(got[i]) && isnan(want[i]))) {
      if (bad++ == 0) {
        fprintf(stderr, "  %s: out[%u] compiled %.9g, walker %.9g\n", what, i, got[i], want[i]);
      }
    }
  }
  CHECK_EQ(bad, 0u);
}

static f32 X[4096], W[4096], B[OUT_CH];
static void fill(void) {
  u32 s = 1;
  for (u32 i = 0; i < 4096; i++) {
    s = s * 1664525u + 1013904223u;
    X[i] = (f32)(s >> 8) / 16777216.0f - 0.5f;
    s = s * 1664525u + 1013904223u;
    W[i] = (f32)(s >> 8) / 16777216.0f - 0.5f;
  }
  B[0] = 0.25f;
  B[1] = -1.5f;
}

// Input rows of n elements, k taps, p zeros of padding.
static RowKernel conv(u32 n, u32 k, u32 p) {
  u32  m   = n + 2 * p - k + 1;
  Term in  = buffer(IN_CH * n, 1), w = buffer(OUT_CH * IN_CH * k, 2), b = buffer(OUT_CH, 3);
  Term out = buffer(OUT_CH * m, 0);
  Term c   = uop_range(0, KAX_LOOP, OUT_CH), x = uop_range(1, KAX_LOOP, m);
  Term s   = uop_range(2, KAX_REDUCE, IN_CH), t = uop_range(3, KAX_REDUCE, k);
  Term at  = iadd(x, t);
  Term el  = uop_index_e(in, iadd(imul(s, n), iadd(at, icst(-(i32)p))));
  if (p > 0) {
    Term from = uop_int_binary(UOP_ILT, icst((i32)p - 1), at);
    Term to   = uop_int_binary(UOP_ILT, at, icst((i32)(n + p)));
    el = uop_iwhere(uop_int_binary(UOP_IAND, from, to), el, uop_invalid());
  }
  Term tap  = uop_index_e(w, iadd(imul(iadd(imul(c, IN_CH), s), k), t));
  Term sum  = uop_reduce_ranges(REDUCE_SUM, 2, (Term[]){ s, t }, uop_binary(UOP_MUL, el, tap));
  Term root = uop_store(out, iadd(imul(c, m), x), uop_binary(UOP_ADD, sum, uop_index_e(b, c)));
  return (RowKernel){ root, out, { in, w, b }, 3, OUT_CH * m,
                      { IN_CH * n, OUT_CH * IN_CH * k, OUT_CH }, { X, W, B } };
}

static void test_padded_conv(void) {
  static const u32 shapes[][3] = { { 32, 3, 1 }, { 19, 3, 1 }, { 24, 5, 2 }, { 33, 4, 3 }, { 40, 1, 2 } };
  for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
    RowKernel k = conv(shapes[i][0], shapes[i][1], shapes[i][2]);
    check_kernel(&k, 1, "padded conv");
  }
}

// Some taps read padding alone, or on both sides of the input at once.
static void test_padding_wider_than_input(void) {
  RowKernel k = conv(9, 25, 12);
  check_kernel(&k, 1, "wide padding");
  k = conv(3, 9, 8);
  check_kernel(&k, 1, "short input");
}

// A padded element is a zero that still multiplies its weight: 0 * inf is NaN.
static void test_infinite_weight_meets_padding(void) {
  f32 keep = W[2];
  W[2] = INFINITY;
  RowKernel k = conv(21, 3, 1);
  check_kernel(&k, 1, "infinite weight");
  W[2] = keep;
}

static void test_plain_conv(void) {
  RowKernel k = conv(27, 5, 0);
  check_kernel(&k, 1, "plain conv");
}

static RowKernel column_fold(u32 kind, u32 rows, u32 n) {
  Term in  = buffer(rows * n, 1), out = buffer(n, 0);
  Term x   = uop_range(1, KAX_LOOP, n), i = uop_range(2, KAX_REDUCE, rows);
  Term red = uop_reduce_ranges(kind, 1, &i, uop_index_e(in, iadd(imul(i, n), x)));
  return (RowKernel){ uop_store(out, x, red), out, { in }, 1, n, { rows * n }, { X } };
}

// tinygrad's lowered kernels name a reduce's axis, not its RANGE; the walker takes
// only the latter.
static void test_sum_by_axis_number(void) {
  static f32 got[32], want[32];
  RowKernel k = column_fold(REDUCE_SUM, 6, 32);
  CHECK(run_walker(&k, want));
  Term in = uop_reduce_src(heap_read(term_val(k.root) + 2));
  k.root  = uop_store(k.out, uop_range(1, KAX_LOOP, 32), uop_reduce(REDUCE_SUM, 2, in));
  render(&k);
  CHECK(strstr(SRC, "_acc2[") == NULL);
  CHECK(run_compiled(&k, got));
  CHECK(memcmp(got, want, sizeof got) == 0);
}

static void test_column_fold(void) {
  RowKernel k = column_fold(REDUCE_SUM, 30, 100);
  check_kernel(&k, 1, "column sum");
  k = column_fold(REDUCE_SUM, 5, 100);         // short enough to unroll
  check_kernel(&k, 1, "short columns");
  k = column_fold(REDUCE_SUM, 24, 100);        // four rows at a time
  check_kernel(&k, 1, "columns in blocks");
  CHECK(strstr(SRC, "_b2 += 4") != NULL);
  k = column_fold(REDUCE_MAX, 30, 100);
  check_kernel(&k, 1, "column max");
  k = column_fold(REDUCE_SUM, 30, 7);          // shorter than a vector
  check_kernel(&k, 0, "short row");
}

// Rows of n elements, k taps, p zeros of padding on each side, s channels.
static RowKernel data_grad(u32 n, u32 k, u32 p, u32 chans) {
  u32  m   = n + 2 * p, big = m + 1;
  Term g   = buffer(chans * n, 1), w = buffer(chans * OUT_CH * k, 2), out = buffer(OUT_CH * n, 0);
  Term c   = uop_range(0, KAX_LOOP, OUT_CH), x = uop_range(1, KAX_LOOP, n);
  Term win = uop_range(3, KAX_REDUCE, k + 1), s = uop_range(2, KAX_REDUCE, chans);
  Term at  = iadd(x, imul(win, m));
  Term in  = uop_int_binary(UOP_ILT, at, icst((i32)(k * big - p)));
  Term y   = uop_iwhere(in, iadd(at, icst((i32)p)), uop_invalid());
  Term tap = uop_int_binary(UOP_IDIV, y, icst((i32)big)), pos = uop_int_binary(UOP_IMOD, y, icst((i32)big));
  Term ok  = uop_int_binary(UOP_IAND, in, uop_int_binary(UOP_ILT, pos, icst((i32)n)));
  Term gv  = uop_index_e(g, iadd(imul(s, n), uop_iwhere(ok, pos, uop_invalid())));
  Term wv  = uop_index_e(w, iadd(imul(iadd(imul(s, OUT_CH), c), k), tap));
  Term sum = uop_reduce_ranges(REDUCE_SUM, 1, &s, uop_binary(UOP_MUL, wv, gv));
  Term all = uop_reduce_ranges(REDUCE_SUM, 1, &win, uop_iwhere(ok, sum, uop_invalid()));
  return (RowKernel){ uop_store(out, iadd(imul(c, n), x), all), out, { g, w }, 2, OUT_CH * n,
                      { chans * n, chans * OUT_CH * k }, { X, W } };
}

static void test_data_gradient(void) {
  static const u32 shapes[][4] = { { 32, 3, 1, 40 }, { 40, 5, 2, 33 }, { 17, 3, 1, 34 }, { 64, 2, 1, 64 }, { 8, 7, 3, 36 } };
  for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
    RowKernel k = data_grad(shapes[i][0], shapes[i][1], shapes[i][2], shapes[i][3]);
    check_kernel(&k, 1, "data gradient");
    CHECK(strstr(SRC, "_acc3[") != NULL);
  }
  RowKernel k = data_grad(32, 3, 1, 16);       // too few channels for an array of their sums
  check_kernel(&k, 0, "data gradient of few channels");
}

// Adds up overlapping windows: k taps at each of n positions, read a window apart.
static RowKernel overlap_add(u32 n, u32 k, u32 p) {
  u32  m   = n + 2 * p, big = m + 1, tall = 2;
  Term g   = buffer(n * tall * OUT_CH * k, 1), out = buffer(tall * OUT_CH * n, 0);
  Term r   = uop_range(4, KAX_LOOP, tall), c = uop_range(0, KAX_LOOP, OUT_CH), x = uop_range(1, KAX_LOOP, n);
  Term win = uop_range(2, KAX_REDUCE, k + 1), at = iadd(x, imul(win, m));
  Term in  = uop_int_binary(UOP_ILT, at, icst((i32)(k * big - p)));
  Term y   = uop_iwhere(in, iadd(at, icst((i32)p)), uop_invalid());
  Term tap = uop_int_binary(UOP_IDIV, y, icst((i32)big)), pos = uop_int_binary(UOP_IMOD, y, icst((i32)big));
  Term ok  = uop_int_binary(UOP_IAND, in, uop_int_binary(UOP_ILT, pos, icst((i32)n)));
  Term row = uop_int_binary(UOP_ILT, r, win);  // a condition beside the row
  Term el  = uop_index_e(g, iadd(imul(iadd(imul(iadd(imul(uop_iwhere(ok, pos, uop_invalid()), tall), r), OUT_CH), c), k), tap));
  Term sum = uop_reduce_ranges(REDUCE_SUM, 1, &win, uop_iwhere(uop_int_binary(UOP_IAND, ok, row), el, uop_invalid()));
  return (RowKernel){ uop_store(out, iadd(imul(iadd(imul(r, OUT_CH), c), n), x), sum), out, { g }, 1,
                      tall * OUT_CH * n, { n * tall * OUT_CH * k }, { X } };
}

static void test_overlap_add(void) {
  static const u32 shapes[][3] = { { 24, 5, 0 }, { 32, 3, 1 }, { 17, 5, 2 }, { 8, 7, 3 }, { 64, 2, 1 } };
  for (u32 i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
    RowKernel k = overlap_add(shapes[i][0], shapes[i][1], shapes[i][2]);
    check_kernel(&k, 1, "overlap add");
    CHECK(strstr(SRC, "unroll(full)") != NULL);
  }
  RowKernel k = overlap_add(8, 39, 0);         // too many windows to unroll
  check_kernel(&k, 1, "many windows");
  CHECK(strstr(SRC, "unroll(full)") == NULL);
}

static Term padded_index(Term at, u32 lo, u32 n) {
  Term ok = uop_int_binary(UOP_IAND, uop_int_binary(UOP_ILT, icst((i32)lo - 1), at),
                           uop_int_binary(UOP_ILT, at, icst((i32)(n + lo))));
  return uop_iwhere(ok, iadd(at, icst(-(i32)lo)), uop_invalid());
}

// Every step-th row of b images of n by n, flipped or not, then padded by lo and hi.
static RowKernel padded_rows(u32 b, u32 n, u32 step, u32 lo, u32 hi, int flip) {
  u32  m   = n + lo + hi, rows = (m + step - 1) / step;
  Term in  = buffer(b * n * n, 1), out = buffer(b * rows * m, 0);
  Term i   = uop_range(0, KAX_LOOP, b), r = uop_range(1, KAX_LOOP, rows), x = uop_range(2, KAX_LOOP, m);
  Term y   = padded_index(imul(r, step), lo, n), c = padded_index(x, lo, n);
  Term col = flip ? uop_int_binary(UOP_ISUB, icst((i32)n - 1), c) : c;
  Term el  = uop_index_e(in, iadd(iadd(imul(i, n * n), imul(y, n)), col));
  Term ok  = uop_int_binary(UOP_IAND, heap_read(term_val(y)), heap_read(term_val(c)));
  Term val = uop_binary(UOP_MUL, uop_iwhere(ok, el, uop_invalid()), uop_const(DT_FP32, 0x40400000u));
  return (RowKernel){ uop_store(out, iadd(iadd(imul(i, rows * m), imul(r, m)), x), val), out, { in }, 1,
                      b * rows * m, { b * n * n }, { X } };
}

// clang 18 computes `r * 32 + (x - P)` as `r * 32 | (x - P)`, which holds where the
// guard does, and then loads a vector from the address of an element outside it.
static void test_padded_rows(void) {
  static const u32 shapes[][5] = { { 3, 32, 2, 2, 3 }, { 1, 64, 2, 2, 3 }, { 3, 32, 1, 1, 1 }, { 3, 32, 1, 2, 0 },
                                   { 6, 16, 1, 3, 3 }, { 6, 16, 2, 1, 0 }, { 3, 28, 2, 2, 2 }, { 9, 8, 1, 2, 1 } };
  for (u32 i = 0; i < 2 * sizeof shapes / sizeof shapes[0]; i++) {
    u32 const *s = shapes[i / 2];
    RowKernel  k = padded_rows(s[0], s[1], s[2], s[3], s[4], i % 2 == 1);
    check_kernel(&k, 0, i % 2 == 1 ? "flipped, padded rows" : "padded rows");
    CHECK(strstr(SRC, "(in0 + ") != NULL);
    // The guard alone tests for the padding, not the load's coordinates.
    char const *mark = strstr(SRC, "INVALID");
    CHECK(mark != NULL && strstr(mark + 1, "INVALID") == NULL);
  }
}

// A split axis is another form's decision.
static void test_opt_keeps_its_form(void) {
  RowKernel k = conv(30, 3, 1);
  k.root = uop_dag_apply_kopt(k.root, (KOpt){ KOP_UPCAST, 1, 3 });
  CHECK(k.root != 0);
  check_kernel(&k, 0, "upcast row");
}

// out[b,c,x] = in[b,c,x] + bias[c], x in lanes of 4 and named first in the address,
// as a convolution's bias comes out of the scheduler: the loops still nest by axis
// number, x innermost.
static void test_loops_nest_by_axis_number(void) {
  u32       n[1] = { 2 * 8 * 32 };
  Term      out = buffer(n[0], 0), in = buffer(n[0], 1), bias = buffer(8, 2);
  Term      b = uop_range(0, KAX_LOOP, 2), c = uop_range(1, KAX_LOOP, 8), x = uop_range(2, KAX_LOOP, 32);
  Term      at = iadd(iadd(x, imul(b, 8 * 32)), imul(c, 32));
  Term      root = uop_store(out, at, uop_binary(UOP_ADD, uop_index_e(in, at), uop_index_e(bias, c)));
  RowKernel k = { uop_dag_apply_kopt(root, (KOpt){ KOP_UPCAST, 2, 4 }), out, { in, bias }, 2, n[0], { n[0], 8 }, { X, W } };
  CHECK(k.root != 0 && k.root != root);
  check_kernel(&k, 0, "bias");
  char const *loop[3] = { strstr(SRC, "for (uint a0 "), strstr(SRC, "for (uint a1 "), strstr(SRC, "for (uint a2 ") };
  CHECK(loop[0] != NULL && loop[1] != NULL && loop[2] != NULL && loop[0] < loop[1] && loop[1] < loop[2]);
}

int main(void) {
  thvm_init();
  fill();
  TEST_BEGIN("row-store/padded-conv");
  test_padded_conv();
  TEST_BEGIN("row-store/padding-wider-than-input");
  test_padding_wider_than_input();
  TEST_BEGIN("row-store/infinite-weight-meets-padding");
  test_infinite_weight_meets_padding();
  TEST_BEGIN("row-store/plain-conv");
  test_plain_conv();
  TEST_BEGIN("row-store/column-fold");
  test_column_fold();
  TEST_BEGIN("row-store/sum-by-axis-number");
  test_sum_by_axis_number();
  TEST_BEGIN("row-store/data-gradient");
  test_data_gradient();
  TEST_BEGIN("row-store/overlap-add");
  test_overlap_add();
  TEST_BEGIN("row-store/padded-rows");
  test_padded_rows();
  TEST_BEGIN("row-store/opt-keeps-its-form");
  test_opt_keeps_its_form();
  TEST_BEGIN("row-store/loops-nest-by-axis-number");
  test_loops_nest_by_axis_number();
  thvm_free();
  TEST_REPORT();
}
