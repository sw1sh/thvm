// Heap layout: [NUM(bits)], ext the dtype; a 64-bit dtype adds
// [NUM(high 32 bits)], so its payload is the whole value, as tinygrad's arg is.
// A narrower float's payload is the value's f32 bits truncated to the dtype
// (tinygrad DType.const, dtype.py:79-84), a narrower integer's its low 32 bits.
// The low cell alone does not say an f64 is 0 (that of 1.0 is): read a CONST
// with uop_const_float, uop_const_int or uop_const_payload.

// The cache returns the CONST already built: CONSTs are immutable and
// materialize dedups by heap loc, so a shared CONST is one kernel input.  It is
// reset wherever the heap is freed or compacted (thvm_init / free / reset, GC).
#define UOP_CONST_CACHE_CAP  (1u << 14)
typedef struct {
  u64  key;                                      // 0 = empty
  u64  bits;
  Term term;
} UopConstSlot;
static UopConstSlot UOP_CONST_CACHE[UOP_CONST_CACHE_CAP];
static u32          UOP_CONST_CACHE_SIZE = 0;

fn void uop_const_cache_reset(void) {
  memset(UOP_CONST_CACHE, 0, sizeof(UOP_CONST_CACHE));
  UOP_CONST_CACHE_SIZE = 0;
}

fn int uop_const_dtype_wide(u32 dtype) {
  return dtype == DT_INT64 || dtype == DT_UINT64 || dtype == DT_FP64;
}

static inline u64 uop_const_key(u32 dtype) {
  // Bit 63 keeps a key off the empty slot's 0.  The context slot (bits 48..51)
  // keeps a Term, whose heap loc is valid only in its context, from another.
  u64 ctx = (u64)thvm_context_current() & 0xF;
  return (u64)dtype | (ctx << 48) | (1ULL << 63);
}

// f16 / bf16 / fp8 round-trip the f32 payload through their storage
// encoding, so equal values at the dtype share one cache entry.
static u32 uop_const_truncate(u32 dtype, u32 bits) {
  switch (dtype_kind(dtype)) {
    case DK_FP16:
    case DK_BF16:
    case DK_FP8: {
      f32 v;
      u16 storage = 0;
      memcpy(&v, &bits, sizeof v);
      from_fp32_lane(&storage, dtype, &v, 1);
      to_fp32_lane(&v, &storage, dtype, 1);
      memcpy(&bits, &v, sizeof bits);
      return bits;
    }
    default:
      return bits;
  }
}

static Term uop_const_alloc(u32 dtype, u64 bits) {
  int wide = uop_const_dtype_wide(dtype);
  u64 loc  = heap_alloc(wide ? 2 : 1);
  heap_set(loc, term_new(0, TAG_NUM, dtype, (u32)bits));
  if (wide) {
    heap_set(loc + 1, term_new(0, TAG_NUM, 0, (u32)(bits >> 32)));
  }
  return term_new(0, TAG_UOP, UOP_CONST, loc);
}

// A CONST of `dtype` whose payload is `bits`: every 64 bits for a 64-bit
// dtype, else the low 32 as uop_const takes them.
fn Term uop_const64(u32 dtype, u64 bits) {
  if (!uop_const_dtype_wide(dtype)) {
    bits = uop_const_truncate(dtype, (u32)bits);
  }
  u64 key  = uop_const_key(dtype);
  u32 mask = UOP_CONST_CACHE_CAP - 1;
  u64 mix  = key ^ bits ^ (bits >> 29);
  u32 h    = (u32)(mix ^ (mix >> 32));
  h ^= h >> 13;  h *= 0x5bd1e995u;  h ^= h >> 15;
  for (u32 probe = 0; probe < UOP_CONST_CACHE_CAP; probe++) {
    u32 i = (h + probe) & mask;
    UopConstSlot *s = &UOP_CONST_CACHE[i];
    if (s->key == key && s->bits == bits) {
      return s->term;
    }
    if (s->key == 0) {
      s->key  = key;
      s->bits = bits;
      s->term = uop_const_alloc(dtype, bits);
      UOP_CONST_CACHE_SIZE++;
      return s->term;
    }
  }
  // A full cache returns an unshared CONST rather than fail.
  return uop_const_alloc(dtype, bits);
}

// A CONST of `dtype` holding v.  An integer dtype takes its truncation, through
// 64 bits so 0xFFFFFFFF stays itself, where (i32) of it overflows to INT32_MIN.
fn Term uop_const_of(u32 dtype, f64 v) {
  u64 bits;
  if (dtype == DT_FP64) {
    memcpy(&bits, &v, sizeof bits);
  } else if (dtype_is_float(dtype)) {
    f32 f = (f32)v;
    u32 b;
    memcpy(&b, &f, sizeof b);
    bits = b;
  } else {
    bits = (v >= 0) ? (u64)v : (u64)(i64)v;
  }
  return uop_const64(dtype, bits);
}

// A 32-bit payload: a float's f32 bits, an f64's too; for a 64-bit integer
// dtype the value, sign-extended if the dtype is signed.
fn Term uop_const(u32 dtype, u32 bits) {
  if (dtype == DT_INT64) {
    return uop_const64(dtype, (u64)(i64)(i32)bits);
  }
  if (dtype == DT_FP64) {
    f32 v;
    memcpy(&v, &bits, sizeof v);
    return uop_const_of(dtype, v);
  }
  return uop_const64(dtype, bits);
}

// The payload of the CONST `t`: the value of an integer dtype, extended to 64
// bits by the dtype's sign (a bool's 0 or 1), an f64's 64 bits, the f32 bits of
// a narrower float.
fn u64 uop_const_payload(Term t) {
  u64  loc   = term_val(t);
  Term num   = heap_read(loc);
  u32  dtype = term_ext(num);
  u32  lo    = (u32)term_val(num);
  if (uop_const_dtype_wide(dtype)) {
    return ((u64)(u32)term_val(heap_read(loc + 1)) << 32) | lo;
  }
  if (dtype_kind(dtype) == DK_SINT) {
    return (u64)(i64)(i32)lo;
  }
  return lo;
}

// 1 with *out = the value when `t` is a CONST of an integer dtype.
fn int uop_const_int(Term t, i64 *out) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_CONST) {
    return 0;
  }
  Term num = heap_read(term_val(t));
  if (term_tag(num) != TAG_NUM || !dtype_is_int(term_ext(num))) {
    return 0;
  }
  *out = (i64)uop_const_payload(t);
  return 1;
}

// 1 with *out = the value when `t` is a CONST of a float dtype.
fn int uop_const_float(Term t, f64 *out) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_CONST) {
    return 0;
  }
  Term num = heap_read(term_val(t));
  if (term_tag(num) != TAG_NUM || !dtype_is_float(term_ext(num))) {
    return 0;
  }
  u64 bits = uop_const_payload(t);
  if (term_ext(num) == DT_FP64) {
    memcpy(out, &bits, sizeof *out);
  } else {
    u32 b = (u32)bits;
    f32 f;
    memcpy(&f, &b, sizeof f);
    *out = f;
  }
  return 1;
}

// 1 with *out for any CONST: a 64-bit dtype's payload, else the 32-bit one
// sign-extended (a float's f32 bits), as a pattern reads a coefficient or a 0.
fn int uop_const_raw(Term t, i64 *out) {
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_CONST) {
    return 0;
  }
  Term num = heap_read(term_val(t));
  if (term_tag(num) != TAG_NUM) {
    return 0;
  }
  *out = uop_const_dtype_wide(term_ext(num)) ? (i64)uop_const_payload(t) : (i64)(i32)term_val(num);
  return 1;
}

// An index constant: int32 when `v` fits, else int64, so a sum or offset past
// 2^31 keeps its value (the renderer widens the nodes over it).
fn Term uop_index_const(i64 v) {
  if (v >= INT32_MIN && v <= INT32_MAX) {
    return uop_const(DT_INT32, (u32)(i32)v);
  }
  return uop_const64(DT_INT64, (u64)v);
}
