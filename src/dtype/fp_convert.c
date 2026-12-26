// dtype/fp_convert.c -- bit-level conversions between IEEE-754 half /
// bfloat16 and the native f32 / f64 ALUs.  All routines round-to-
// nearest-even and handle the IEEE special values (zero, denormals,
// infinity, NaN) per the standard.
//
// Reference: tinygrad's float_to_bf16 (dtype.py:221-225) for the
// banker's-rounding bf16 path; tinygrad relies on Python `struct`
// pack/unpack for fp16, so we either use clang's `_Float16`
// builtin (when available -- arm64 and recent Intel + -mf16c) or a
// manual bit-pack fallback.
//
// On macOS arm64 (the primary dev platform) `_Float16` is always
// available; the fallback path keeps us portable to Linux x86 builds
// without the -mf16c flag.

#if defined(__SIZEOF_FLOAT16__) || defined(__ARM_FP16_FORMAT_IEEE) || defined(__FLT16_DIG__)
  #define THVM_HAVE_FLOAT16_BUILTIN 1
#else
  #define THVM_HAVE_FLOAT16_BUILTIN 0
#endif

// One text is both compiled here and written into each C kernel's prologue
// (THVM_HALF_SRC), so a kernel and the walker convert alike; no branch, so clang
// vectorizes it.
#define THVM_HALF_TEXT(...) __VA_ARGS__ static char const THVM_HALF_SRC[] = #__VA_ARGS__;

// fp16 (1 sign / 5 exp / 10 mantissa).  Decoding: a subnormal is mant * 2^-24.
// Encoding: 0.5 has 2^-24 as its last place, so adding it rounds a subnormal result
// to nearest even; a normal one rounds in the integer add, whose carry bumps the
// exponent, up to inf.  A NaN keeps its top payload bits and comes out quiet, as the
// hardware conversions (x86 F16C, arm64 FCVT) deliver it.
// bf16 (1 sign / 8 exp / 7 mantissa) is the high half of an f32; encoding rounds to
// nearest even (tinygrad/dtype.py:221-225), any NaN to the quiet one of its sign.
THVM_HALF_TEXT(
static inline float thvm_h2f_bits(unsigned short h) {
  unsigned m = h & 0x7fffu, b;
  float    f = (float)(int)m * 0x1p-24f;
  memcpy(&b, &f, sizeof b);
  b = m < 0x400u ? b : (m << 13) + 0x38000000u;
  b = m < 0x7c00u ? b : (m << 13) | 0x7f800000u | (m > 0x7c00u ? 0x400000u : 0u);
  b |= (h & 0x8000u) << 16;
  memcpy(&f, &b, sizeof f);
  return f;
}
static inline unsigned short thvm_f2h_bits(float f) {
  unsigned x, a, s, n;
  float    m;
  memcpy(&x, &f, sizeof x);
  a = x & 0x7fffffffu;
  s = a < 0x38800000u ? a : 0u;
  memcpy(&m, &s, sizeof m);
  m += 0.5f;
  memcpy(&s, &m, sizeof s);
  n = (a - 0x38000000u + 0xfffu + ((a >> 13) & 1u)) >> 13;
  n = a < 0x38800000u ? s - 0x3f000000u : n;
  n = a < 0x47800000u ? n : 0x7c00u;
  n = a > 0x7f800000u ? 0x7e00u | ((a >> 13) & 0x3ffu) : n;
  return (unsigned short)(n | ((x >> 16) & 0x8000u));
}
static inline float thvm_bf2f(unsigned short h) {
  unsigned b = (unsigned)h << 16;
  float    f;
  memcpy(&f, &b, sizeof f);
  return f;
}
static inline unsigned short thvm_f2bf(float f) {
  unsigned x;
  memcpy(&x, &f, sizeof x);
  return (unsigned short)((x & 0x7fffffffu) > 0x7f800000u ? ((x >> 16) & 0x8000u) | 0x7fc0u
                                                          : (x + 0x7fffu + ((x >> 16) & 1u)) >> 16);
}
)

// The conversions fp16_to_f32 and f32_to_fp16 fall back to without _Float16, built on
// every platform so tests can hold them to the builtin.
f32 fp16_to_f32_manual(u16 h) {
  return thvm_h2f_bits(h);
}

u16 f32_to_fp16_manual(f32 v) {
  return thvm_f2h_bits(v);
}

f32 fp16_to_f32(u16 h) {
#if THVM_HAVE_FLOAT16_BUILTIN
  _Float16 v;
  memcpy(&v, &h, sizeof(v));
  return (f32)v;
#else
  return fp16_to_f32_manual(h);
#endif
}

u16 f32_to_fp16(f32 v) {
#if THVM_HAVE_FLOAT16_BUILTIN
  _Float16 h = (_Float16)v;
  u16 bits;
  memcpy(&bits, &h, sizeof(bits));
  return bits;
#else
  return f32_to_fp16_manual(v);
#endif
}

f32 bf16_to_f32(u16 b) {
  return thvm_bf2f(b);
}

u16 f32_to_bf16(f32 v) {
  return thvm_f2bf(v);
}
