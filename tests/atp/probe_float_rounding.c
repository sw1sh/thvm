// probe_float_rounding.c -- thvm's float conversions on every input.
//
//   bin/probe_float_rounding [THREADS]
//
// The oracle of a format with m mantissa bits and exponent bias b is its
// table of non-negative finite values, value(e, f) = f * 2^(1 - b - m) for
// e = 0 and (2^m + f) * 2^(e - b - m) above, the definition that
// tests/atp/float_rounding/SmallFloats.wl states. A finite input rounds to
// the nearest value, a tie to the even pattern; past the largest value it
// rounds by the same rule against the next step, value(maxfin + 1), and a
// result above the largest value is the format's overflow: inf for BF16 and
// FP16, the largest value for FP8, which saturates finite overflow as
// tinygrad's float_to_fp8 does (dtype.py:245-282).
//
// Checks, each printed with its number of inputs and of mismatches:
//   - every non-negative finite f32 through each narrowing conversion, and
//     its negation, which must give the same pattern with the sign bit;
//   - inf and every NaN through each conversion, against its documented rule
//     (src/dtype/fp8.c, src/dtype/fp_convert.c);
//   - every pattern of each format through each decoder, and every finite
//     pattern through decode and then each encoder, which must give it back;
//   - NVFP4 dequantization: an E2M1 value times an E4M3 scale is exact in
//     BF16 and FP16, so every such product encodes to a pattern that decodes
//     to it.
// Exits 1 on any mismatch, after printing the first few of each check.
#include "../../src/thvm.c"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

typedef struct {
  char const *name;
  int         m, bias, bits;
  u32         maxfin;     // the largest finite non-negative pattern
  int         saturate;   // finite overflow gives maxfin, not maxfin + 1
  f64        *val;        // val[0 .. maxfin + 1]; the last is the step past maxfin
} Fmt;

enum { F_BF16, F_FP16, F_E4M3, F_E5M2, F_E2M1, NFMT };
static Fmt FMTS[NFMT] = {
  {"bf16", 7, 127, 16, 0x7F7F, 0, NULL},
  {"fp16", 10, 15, 16, 0x7BFF, 0, NULL},
  {"e4m3", 3, 7, 8, 0x7E, 1, NULL},
  {"e5m2", 2, 15, 8, 0x7B, 1, NULL},
  {"e2m1", 1, 1, 4, 0x7, 1, NULL},
};

static f64 fmt_value(Fmt const *F, u32 b) {
  u32 e = b >> F->m;
  u32 f = b & ((1u << F->m) - 1u);
  return e == 0 ? ldexp((f64)f, 1 - F->bias - F->m)
                : ldexp((f64)((1u << F->m) + f), (int)e - F->bias - F->m);
}

// The nearest pattern to x >= 0, ties to even; *hint is at most the largest i
// with val[i] <= x and moves up to it, so ascending inputs cost O(1) each.
static u32 nearest(Fmt const *F, f64 x, u32 *hint) {
  u32 i = *hint;
  while (i < F->maxfin && F->val[i + 1] <= x) {
    i++;
  }
  *hint = i;
  if (F->val[i] == x) {
    return i;
  }
  f64 mid = (F->val[i] + F->val[i + 1]) / 2;   // exact: both are short dyadics
  u32 r   = x < mid ? i : x > mid ? i + 1 : ((i & 1) ? i + 1 : i);
  if (r > F->maxfin) {
    r = F->saturate ? F->maxfin : F->maxfin + 1;
  }
  return r;
}

static u32 hint_for(Fmt const *F, f64 x) {
  u32 lo = 0, hi = F->maxfin;
  while (lo < hi) {
    u32 mid = (lo + hi + 1) / 2;
    if (F->val[mid] <= x) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  return lo;
}

static u32 enc_bf16(f32 x)      { return f32_to_bf16(x); }
static u32 enc_fp16(f32 x)      { return f32_to_fp16(x); }
static u32 enc_fp16m(f32 x)     { return f32_to_fp16_manual(x); }
static u32 enc_e4m3(f32 x)      { return f32_to_fp8e4m3(x); }
static u32 enc_e5m2(f32 x)      { return f32_to_fp8e5m2(x); }
static u32 enc_e4m3_sat(f32 x)  { return f32_to_fp8e4m3_sat(x); }
static u32 enc_e5m2_sat(f32 x)  { return f32_to_fp8e5m2_sat(x); }

static f32 dec_bf16(u32 b)      { return bf16_to_f32((u16)b); }
static f32 dec_fp16(u32 b)      { return fp16_to_f32((u16)b); }
static f32 dec_fp16m(u32 b)     { return fp16_to_f32_manual((u16)b); }
static f32 dec_e4m3(u32 b)      { return fp8e4m3_to_f32((u8)b); }
static f32 dec_e5m2(u32 b)      { return fp8e5m2_to_f32((u8)b); }

// The documented result of inf or a NaN (sign bit off; the caller adds it).
static u32 nan_bf16(u32 x32)     { (void)x32; return 0x7FC0u; }
static u32 nan_fp16(u32 x32)     { return 0x7C00u | 0x200u | ((x32 & 0x7FFFFFu) >> 13); }
static u32 nan_fp8(u32 x32)      { (void)x32; return 0x7Fu; }
static u32 nan_e4m3_sat(u32 x32) { (void)x32; return 0x7Fu; }
static u32 nan_e5m2_sat(u32 x32) { return 0x7Cu | ((x32 >> 21) & 0x3u); }

typedef struct {
  char const *name;
  int         fmt;
  u32       (*enc)(f32);
  u32         inf;               // the pattern of +inf
  u32       (*nan)(u32);
} Conv;

static Conv CONVS[] = {
  {"f32_to_bf16",        F_BF16, enc_bf16,     0x7F80u, nan_bf16},
  {"f32_to_fp16",        F_FP16, enc_fp16,     0x7C00u, nan_fp16},
  {"f32_to_fp16_manual", F_FP16, enc_fp16m,    0x7C00u, nan_fp16},
  {"f32_to_fp8e4m3",     F_E4M3, enc_e4m3,     0x7Fu,   nan_fp8},
  {"f32_to_fp8e5m2",     F_E5M2, enc_e5m2,     0x7Cu,   nan_fp8},
  {"f32_to_fp8e4m3_sat", F_E4M3, enc_e4m3_sat, 0x7Eu,   nan_e4m3_sat},
  {"f32_to_fp8e5m2_sat", F_E5M2, enc_e5m2_sat, 0x7Bu,   nan_e5m2_sat},
};
#define NCONV ((int)(sizeof CONVS / sizeof CONVS[0]))

typedef struct {
  char const *name;
  int         fmt;
  f32       (*dec)(u32);
} Dec;

static Dec DECS[] = {
  {"bf16_to_f32",        F_BF16, dec_bf16},
  {"fp16_to_f32",        F_FP16, dec_fp16},
  {"fp16_to_f32_manual", F_FP16, dec_fp16m},
  {"fp8e4m3_to_f32",     F_E4M3, dec_e4m3},
  {"fp8e5m2_to_f32",     F_E5M2, dec_e5m2},
};
#define NDEC ((int)(sizeof DECS / sizeof DECS[0]))

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int failures = 0;

typedef struct {
  char const *name;
  u64         inputs;
  _Atomic u64 bad;
  int         shown;
} Check;

static void miss(Check *c, char const *what, u64 in, u64 got, u64 want) {
  atomic_fetch_add(&c->bad, 1);
  pthread_mutex_lock(&lock);
  if (c->shown < 4) {
    c->shown++;
    printf("  %s %s: input 0x%llx gave 0x%llx, want 0x%llx\n", c->name, what,
           (unsigned long long)in, (unsigned long long)got, (unsigned long long)want);
  }
  pthread_mutex_unlock(&lock);
}

static void report(Check *c) {
  u64 bad = atomic_load(&c->bad);
  printf("%-28s %12llu inputs %10llu mismatches\n", c->name,
         (unsigned long long)c->inputs, (unsigned long long)bad);
  if (bad != 0) {
    failures++;
  }
}

static Check SWEEP[NCONV];
#define CHUNK (1u << 20)
static _Atomic u32 next_chunk = 0;
static u32 const FINITE_END = 0x7F800000u;    // non-negative finite f32 patterns lie below

static void *sweep_worker(void *arg) {
  (void)arg;
  for (;;) {
    u32 c = atomic_fetch_add(&next_chunk, 1);
    u64 lo = (u64)c * CHUNK;
    if (lo >= FINITE_END) {
      return NULL;
    }
    u64 hi = lo + CHUNK < FINITE_END ? lo + CHUNK : FINITE_END;
    u32 hints[NFMT];
    f32 x0;
    u32 b0 = (u32)lo;
    memcpy(&x0, &b0, 4);
    for (int f = 0; f < NFMT; f++) {
      hints[f] = hint_for(&FMTS[f], (f64)x0);
    }
    for (u64 b = lo; b < hi; b++) {
      u32 xb = (u32)b, nb = xb | 0x80000000u;
      f32 x, nx;
      memcpy(&x, &xb, 4);
      memcpy(&nx, &nb, 4);
      u32 want[NFMT];
      for (int f = 0; f < F_E2M1; f++) {
        want[f] = nearest(&FMTS[f], (f64)x, &hints[f]);
      }
      for (int k = 0; k < NCONV; k++) {
        Conv const *cv = &CONVS[k];
        u32 w   = want[cv->fmt];
        u32 got = cv->enc(x);
        if (got != w) {
          miss(&SWEEP[k], "+x", xb, got, w);
        }
        u32 sign = 1u << (FMTS[cv->fmt].bits - 1);
        u32 ngot = cv->enc(nx);
        if (ngot != (w | sign)) {
          miss(&SWEEP[k], "-x", nb, ngot, w | sign);
        }
      }
    }
  }
}

static int same_f32(f32 a, f32 b) {
  u32 ab, bb;
  memcpy(&ab, &a, 4);
  memcpy(&bb, &b, 4);
  return ab == bb;
}

int main(int argc, char **argv) {
  long nthreads = argc > 1 ? atol(argv[1]) : sysconf(_SC_NPROCESSORS_ONLN);
  if (nthreads < 1) {
    nthreads = 1;
  }
  if (nthreads > 128) {
    nthreads = 128;
  }
  for (int f = 0; f < NFMT; f++) {
    Fmt *F = &FMTS[f];
    F->val = malloc((F->maxfin + 2) * sizeof(f64));
    for (u32 b = 0; b <= F->maxfin + 1; b++) {
      F->val[b] = fmt_value(F, b);
    }
  }
  printf("value tables: e2m1 max %g, e4m3 max %g, e5m2 max %g, fp16 max %g, bf16 max %g\n",
         FMTS[F_E2M1].val[FMTS[F_E2M1].maxfin], FMTS[F_E4M3].val[FMTS[F_E4M3].maxfin],
         FMTS[F_E5M2].val[FMTS[F_E5M2].maxfin], FMTS[F_FP16].val[FMTS[F_FP16].maxfin],
         FMTS[F_BF16].val[FMTS[F_BF16].maxfin]);

  // Every finite f32, both signs.
  for (int k = 0; k < NCONV; k++) {
    SWEEP[k].name   = CONVS[k].name;
    SWEEP[k].inputs = 2ull * FINITE_END;
  }
  pthread_t th[128];
  for (long t = 0; t < nthreads; t++) {
    pthread_create(&th[t], NULL, sweep_worker, NULL);
  }
  for (long t = 0; t < nthreads; t++) {
    pthread_join(th[t], NULL);
  }
  printf("finite f32 inputs, %ld threads:\n", nthreads);
  for (int k = 0; k < NCONV; k++) {
    report(&SWEEP[k]);
  }

  // inf and every NaN, both signs.
  printf("inf and NaN inputs:\n");
  for (int k = 0; k < NCONV; k++) {
    Conv const *cv = &CONVS[k];
    u32 sign = 1u << (FMTS[cv->fmt].bits - 1);
    Check c = {cv->name, 0, 0, 0};
    for (u32 mant = 0; mant < 0x800000u; mant++) {
      for (u32 s = 0; s < 2; s++) {
        u32 xb = (s << 31) | 0x7F800000u | mant;
        f32 x;
        memcpy(&x, &xb, 4);
        u32 want = (mant == 0 ? cv->inf : cv->nan(xb)) | (s ? sign : 0);
        u32 got  = cv->enc(x);
        c.inputs++;
        if (got != want) {
          miss(&c, "special", xb, got, want);
        }
      }
    }
    report(&c);
  }

  // Every pattern decodes to its value; every finite pattern encodes back.
  printf("decoders and round trips, every pattern:\n");
  for (int d = 0; d < NDEC; d++) {
    Fmt const *F = &FMTS[DECS[d].fmt];
    u32 sign = 1u << (F->bits - 1);
    Check c = {DECS[d].name, 0, 0, 0};
    for (u32 b = 0; b < (1u << F->bits); b++) {
      u32 mag = b & ~sign;
      f32 got = DECS[d].dec(b);
      c.inputs++;
      if (mag <= F->maxfin) {
        f32 want = (f32)((b & sign) ? -F->val[mag] : F->val[mag]);
        if (!same_f32(got, want)) {
          u32 gb, wb;
          memcpy(&gb, &got, 4);
          memcpy(&wb, &want, 4);
          miss(&c, "finite", b, gb, wb);
        }
      } else {
        int inf_pattern = (F->m == 3) ? 0 : mag == F->maxfin + 1;   // e4m3 has no inf
        int ok = inf_pattern ? (isinf(got) && (signbit(got) != 0) == ((b & sign) != 0)) : isnan(got);
        if (!ok) {
          u32 gb;
          memcpy(&gb, &got, 4);
          miss(&c, inf_pattern ? "inf" : "nan", b, gb, 0);
        }
      }
    }
    report(&c);
  }
  for (int k = 0; k < NCONV; k++) {
    Conv const *cv = &CONVS[k];
    Fmt const *F = &FMTS[cv->fmt];
    u32 sign = 1u << (F->bits - 1);
    char name[64];
    snprintf(name, sizeof name, "%s(decode)", cv->name);
    Check c = {name, 0, 0, 0};
    for (u32 b = 0; b < (1u << F->bits); b++) {
      if ((b & ~sign) > F->maxfin) {
        continue;
      }
      f32 x = (f32)((b & sign) ? -F->val[b & ~sign] : F->val[b & ~sign]);
      u32 got = cv->enc(x);
      c.inputs++;
      if (got != b) {
        miss(&c, "round trip", b, got, b);
      }
    }
    report(&c);
  }

  // NVFP4: an E2M1 value times a finite E4M3 scale is exact in BF16 and FP16.
  printf("NVFP4 dequantization, E2M1 value times E4M3 scale:\n");
  Check nb = {"exact in bf16", 0, 0, 0}, nh = {"exact in fp16", 0, 0, 0};
  Fmt const *A = &FMTS[F_E2M1], *S = &FMTS[F_E4M3];
  for (u32 a = 0; a <= A->maxfin; a++) {
    for (u32 s = 0; s <= S->maxfin; s++) {
      f64 p = A->val[a] * S->val[s];
      f32 x = (f32)p;
      u64 in = ((u64)a << 8) | s;
      nb.inputs++;
      nh.inputs++;
      if ((f64)bf16_to_f32(f32_to_bf16(x)) != p) {
        miss(&nb, "product", in, 0, 0);
      }
      if ((f64)fp16_to_f32(f32_to_fp16(x)) != p) {
        miss(&nh, "product", in, 0, 0);
      }
    }
  }
  report(&nb);
  report(&nh);

  printf("%s\n", failures == 0 ? "every check agrees" : "MISMATCHES");
  return failures == 0 ? 0 : 1;
}
