// probe_sum_error.c: the rounding error of thvm's f32 sums and dot products,
// checked exactly against the standard-model bound.
//
//   bin/probe_sum_error
//
// Realizes SUM reductions and matmuls on the CPU over inputs whose exact sums
// fit a 128-bit integer, and checks each output s^ against the exact s:
//
//   sum of n terms:          (2^24 - (n - 1)) |s^ - s| <= (n - 1) A,  A = sum |x_i|
//   dot product of n terms:  (2^24 - n) |s^ - s| <= n A,              A = sum |x_i y_i|
//
// that is |s^ - s| <= gamma(k) A with gamma(k) = k u / (1 - k u), u = 2^-24,
// which holds for any order of the additions, each rounded to the nearest f32
// (tests/atp/float_rounding/Accumulation.wl proves it for the running sum,
// and the steps of every other order; docs/research/rounding.md).  Every
// input is a whole multiple of a power of two unit (2^-53 for sums, 2^-35 for
// dot products), and so is every rounded partial sum and product, so the
// comparison is in integers of that unit.  The
// kernels run as thvm fires them: hand_opts on unless NOOPT=1, the JIT unless
// THVM_CPU_JIT_WARMUP is large.  Prints each case's worst error as a fraction
// of its bound and exits 1 if any output exceeds it.
#include "../../src/thvm.c"

typedef __int128 i128;

static u64 rng_state = 0x9E3779B97F4A7C15ULL;

static u64 rng(void) {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return rng_state;
}

// A random f32 with a full 24-bit significand, magnitude in [2^lo, 2^hi),
// and a random sign unless `positive`.
static f32 rand_f32(int lo, int hi, int positive) {
  u32 sig = (u32)(rng() & 0x7FFFFF) | 0x800000;
  int e   = lo + (int)(rng() % (u64)(hi - lo));
  f32 v   = ldexpf((f32)sig, e - 23);
  return (positive || (rng() & 1)) ? v : -v;
}

// v as a whole number of units 2^-unit_exp; aborts if it is not one.
static i128 to_units(f32 v, int unit_exp) {
  if (v == 0.0f) {
    return 0;
  }
  int  e;
  f32  m   = frexpf(fabsf(v), &e);
  i64  sig = (i64)ldexpf(m, 24);
  int  sh  = e - 24 + unit_exp;
  i128 r;
  if (sh < 0) {
    if (sig % ((i64)1 << -sh) != 0) {
      fprintf(stderr, "probe_sum_error: %a is not a multiple of 2^-%d\n", (double)v, unit_exp);
      exit(2);
    }
    r = (i128)(sig >> -sh);
  } else {
    r = (i128)sig << sh;
  }
  return v < 0 ? -r : r;
}

static i128 iabs(i128 x) {
  return x < 0 ? -x : x;
}

static Tensor leaf(u32 ndim, u32 const *dims, f32 const *v) {
  Shape s = {0};
  s.ndim = ndim;
  memcpy(s.dims, dims, ndim * sizeof dims[0]);
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, TENS[tid].view.numel * sizeof(f32));
  Tensor t = {term_new(0, TAG_TEN, DT_FP32, tid), DT_FP32, s};
  return t;
}

static f32 *realize_read(Tensor t, u64 n) {
  Term done = term_resolve(thvm_realize(t.t));
  if (term_tag(done) != TAG_TEN) {
    fprintf(stderr, "probe_sum_error: realize failed\n");
    exit(2);
  }
  f32 *out = malloc(n * sizeof *out);
  CPU_BACKEND.buf_read(TENS[(u32)term_val(done)].buf_id, out, n * sizeof *out);
  return out;
}

static int    violations;
static double worst_all;

// One output: its error against k terms and their absolute sum `a`, both in
// units; returns the error as a fraction of the bound gamma(k) a.
static double check(f32 got, i128 exact, i128 a, u32 k, int unit_exp) {
  i128 err = iabs(to_units(got, unit_exp) - exact);
  i128 w   = (i128)1 << 24;
  if ((w - k) * err > (i128)k * a) {
    violations++;
  }
  if (k == 0 || a == 0) {
    return err == 0 ? 0.0 : INFINITY;
  }
  return (double)err * (double)(w - k) / ((double)k * (double)a);
}

typedef enum { MIXED, POSITIVE, CANCEL, ABSORB, NPATTERNS } Pattern;

static char const *pattern_name[NPATTERNS] = {"mixed", "positive", "cancel", "absorb"};

// The f32 `ulps` units in the last place from v, away from zero for ulps > 0.
static f32 ulp_shift(f32 v, int ulps) {
  u32 bits;
  memcpy(&bits, &v, sizeof bits);
  bits = (u32)((i32)bits + ulps);
  memcpy(&v, &bits, sizeof v);
  return v;
}

// n values of a pattern, magnitudes in [2^lo, 2^hi).
static void fill(f32 *v, u64 n, Pattern p, int lo, int hi) {
  int small = hi - 26 > lo ? hi - 26 : lo;
  for (u64 i = 0; i < n; i++) {
    switch (p) {
      case MIXED:    v[i] = rand_f32(lo, hi, 0); break;
      case POSITIVE: v[i] = rand_f32(lo, hi, 1); break;
      // pairs x and a value 1 to 8 ulps from -x: the sum is a few ulps of
      // each pair, far below the sum of magnitudes
      case CANCEL:   v[i] = (i & 1) ? -ulp_shift(v[i - 1], 1 + (int)(rng() % 8)) : rand_f32(hi - 4, hi, 0); break;
      // one value in [2^(hi-1), 2^hi), then ones in [2^(hi-26), 2^(hi-25)),
      // each under its half ulp: a running sum keeps none of them
      case ABSORB:   v[i] = i == 0 ? rand_f32(hi - 1, hi, 1) : rand_f32(small, small + 1, 1); break;
      default:       break;
    }
  }
}

// The rows x n tensor summed over its last axis (rows sums of n terms), or
// over its first (n sums of rows terms) when `axis` is 0.
static void sums(u32 rows, u32 n, int axis, Pattern p) {
  int const lo = -30, hi = 30, unit = 53;
  u64 total = (u64)rows * n;
  f32 *v = malloc(total * sizeof *v);
  fill(v, total, p, lo, hi);
  u32 dims[2] = {rows, n}, ax[1] = {(u32)axis};
  u32 nout = axis == 1 ? rows : n, k = axis == 1 ? n : rows;
  f32 *got = realize_read(nn_reduce(REDUCE_SUM, leaf(2, dims, v), 1, ax, 0), nout);
  double worst = 0.0;
  for (u32 o = 0; o < nout; o++) {
    i128 s = 0, a = 0;
    for (u32 j = 0; j < k; j++) {
      f32 x = axis == 1 ? v[(u64)o * n + j] : v[(u64)j * n + o];
      i128 xu = to_units(x, unit);
      s += xu;
      a += iabs(xu);
    }
    double r = check(got[o], s, a, k - 1, unit);
    worst = r > worst ? r : worst;
  }
  printf("sum   %-8s %7u x %-7u axis %d  %8u terms  worst %.3e of the bound\n",
         pattern_name[p], rows, n, axis, k, worst);
  worst_all = worst > worst_all ? worst : worst_all;
  free(v);
  free(got);
}

// (m x n) @ (n x q): m q dot products of n terms.
static void dots(u32 m, u32 n, u32 q, Pattern p) {
  int const lo = -12, hi = 12, unit = 70;
  f32 *x = malloc((u64)m * n * sizeof *x), *y = malloc((u64)n * q * sizeof *y);
  fill(x, (u64)m * n, p, lo, hi);
  fill(y, (u64)n * q, p == CANCEL ? MIXED : p, lo, hi);
  u32 xd[2] = {m, n}, yd[2] = {n, q};
  f32 *got = realize_read(nn_dot(leaf(2, xd, x), leaf(2, yd, y)), (u64)m * q);
  double worst = 0.0;
  for (u32 i = 0; i < m; i++) {
    for (u32 j = 0; j < q; j++) {
      i128 s = 0, a = 0;
      for (u32 t = 0; t < n; t++) {
        // the exact product of two 24-bit significands, in units 2^-70
        i128 xu = to_units(x[(u64)i * n + t], 35), yu = to_units(y[(u64)t * q + j], 35);
        s += xu * yu;
        a += iabs(xu * yu);
      }
      double r = check(got[(u64)i * q + j], s, a, n, unit);
      worst = r > worst ? r : worst;
    }
  }
  printf("dot   %-8s %5u x %5u x %-5u           %8u terms  worst %.3e of the bound\n",
         pattern_name[p], m, n, q, n, worst);
  worst_all = worst > worst_all ? worst : worst_all;
  free(x);
  free(y);
  free(got);
}

int main(void) {
  thvm_init();
  static u32 const lengths[] = {2, 3, 7, 16, 100, 1000, 4096, 65536, 1u << 20};
  for (u32 i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
    for (int p = 0; p < NPATTERNS; p++) {
      sums(1, lengths[i], 1, (Pattern)p);
      thvm_reset();
    }
  }
  for (int p = 0; p < NPATTERNS; p++) {
    sums(64, 1000, 1, (Pattern)p);
    thvm_reset();
    sums(1000, 64, 0, (Pattern)p);
    thvm_reset();
    sums(3, 70000, 1, (Pattern)p);
    thvm_reset();
  }
  static u32 const dot_shapes[][3] = {{1, 2, 1}, {4, 7, 5}, {16, 100, 16}, {8, 1000, 8}, {2, 1024, 3}, {33, 257, 31}};
  for (u32 i = 0; i < sizeof dot_shapes / sizeof dot_shapes[0]; i++) {
    for (int p = 0; p < NPATTERNS; p++) {
      dots(dot_shapes[i][0], dot_shapes[i][1], dot_shapes[i][2], (Pattern)p);
      thvm_reset();
    }
  }
  printf("worst error %.3e of the bound; %d outputs above it\n", worst_all, violations);
  return violations == 0 ? 0 : 1;
}
